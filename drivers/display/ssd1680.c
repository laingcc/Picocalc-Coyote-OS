/*
 * SSD1680 e-paper, 296 x 128 landscape: the WeAct 2.9" module, including its
 * black/white/red version.  Ported from keyboard-pcb/firmware/epd_ssd1680.py,
 * which was tested on the ZQ-4400 board (2026-11-30).
 *
 * Drawing goes into two 1-bit planes laid out as the panel's own RAM (black
 * and red), so nothing is converted when they are sent.  flush() is called
 * whenever the firmware waits for a key and never blocks for a refresh:
 *
 *   - something changed, nothing refreshing: a fast black/white partial update
 *     (~0.8 s), or a full one if the panel has never been drawn;
 *   - nothing changed for FULL_AFTER_MS after partial updates: one full refresh
 *     (~18 s on the red panel) to clear ghosting and draw red;
 *   - a refresh in progress: check whether it has finished.
 *
 * Colours: Coyote's screens are light on dark.  With INVERT, dark becomes
 * paper and light becomes ink, so the e-paper shows dark text on white.  Pure
 * reds go to the red plane.  A glyph whose two colours land on the same shade
 * is drawn with the opposite one so the text stays readable.
 */

#include <string.h>

#include "gfx/display.h"
#include "drivers/display/displays.h"
#include "drivers/display/display_bus.h"

#define W 296                   /* landscape; the panel is 128 (source) x 296 (gate) */
#define H 128
#define ROW_BYTES (H / 8)
#define PLANE (W * H / 8)
#define INVERT 1
#define FULL_AFTER_MS 30000
#define BUSY_TIMEOUT_MS 40000

enum { PAPER, INK, RED_INK };

static uint8_t bw[PLANE];       /* bit set = white */
static uint8_t rd[PLANE];       /* bit set = red */
static uint8_t shown[PLANE];    /* the black plane the panel shows now */
static bool has_red;
static bool dirty, refreshing, refresh_full, asleep = true, drawn_once;
static int partials;
static uint32_t last_change;

/* Fast black/white waveform for partial updates: Waveshare's table for its
 * SSD1680 2.9" B/W panel (WF_PARTIAL_2IN9).  153 bytes of LUT, then registers
 * 0x3F, 0x03, 0x04 (3 bytes) and 0x2C. */
static const uint8_t LUT_PARTIAL[159] = {
    0x00, 0x40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x80, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x40, 0x40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x00, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x0A, 0, 0, 0, 0, 0, 0x01,
    0x01, 0, 0, 0, 0, 0, 0,
    0x01, 0, 0, 0, 0, 0, 0,
    [144] = 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0, 0, 0,
    0x22, 0x17, 0x41, 0xB0, 0x32, 0x36,
};

static void cmd(uint8_t c, const uint8_t *data, size_t len) { dbus_command(DBUS_EPD, c, data, len); }
static void cmd1(uint8_t c, uint8_t v) { cmd(c, &v, 1); }

static void wait_idle(void) {
    uint32_t t = dbus_millis();
    while (dbus_busy() && dbus_millis() - t < BUSY_TIMEOUT_MS) dbus_delay_ms(2);
}

static int shade(uint32_t rgb) {
    int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    if (r >= 0xC0 && g < 0x80 && b < 0x80) return has_red ? RED_INK : INK;
    int lum = (r * 299 + g * 587 + b * 114) / 1000;
    return INVERT ? (lum >= 96 ? INK : PAPER) : (lum < 128 ? INK : PAPER);
}

/* landscape (x, y) -> panel RAM: gate line = x, source = H - 1 - y */
static inline void put(int x, int y, int s) {
    int px = H - 1 - y;
    int i = x * ROW_BYTES + (px >> 3);
    uint8_t m = 0x80 >> (px & 7);
    if (s == PAPER) { bw[i] |= m; rd[i] &= ~m; }
    else if (s == INK) { bw[i] &= ~m; rd[i] &= ~m; }
    else { bw[i] |= m; rd[i] |= m; }
}

static inline int get(int x, int y) {
    int px = H - 1 - y;
    int i = x * ROW_BYTES + (px >> 3);
    uint8_t m = 0x80 >> (px & 7);
    if (rd[i] & m) return RED_INK;
    return (bw[i] & m) ? PAPER : INK;
}

static void changed(void) {
    dirty = true;
    last_change = dbus_millis();
}

static void epd_fill_rect(int x1, int y1, int x2, int y2, uint32_t rgb) {
    int s = shade(rgb);
    for (int x = x1; x <= x2; x++)
        for (int y = y1; y <= y2; y++) put(x, y, s);
    changed();
}

static void epd_draw_bitmap(int x1, int y1, int width, int height, float scale,
                            uint32_t fg, uint32_t bg, const uint8_t *bits) {
    int f = shade(fg), b = shade(bg);
    if (f == b) f = (b == PAPER) ? INK : PAPER;     /* keep the glyph visible */
    int sw = (int)(width * scale), sh = (int)(height * scale);
    for (int y = y1 < 0 ? 0 : y1; y < y1 + sh && y < H; y++) {
        int sy = (int)((y - y1) / scale);
        if (sy >= height) sy = height - 1;
        for (int x = x1 < 0 ? 0 : x1; x < x1 + sw && x < W; x++) {
            int sx = (int)((x - x1) / scale);
            if (sx >= width) sx = width - 1;
            int bit = sy * width + sx;
            put(x, y, ((bits[bit / 8] >> (7 - bit % 8)) & 1) ? f : b);
        }
    }
    changed();
}

/* Reads back the colours that map to what is shown (so write_rect round-trips). */
static void epd_read_rect(int x1, int y1, int x2, int y2, uint8_t *bgr) {
    static const uint8_t col[3][3] = {
        [PAPER] = {INVERT ? 0x00 : 0xFF, INVERT ? 0x00 : 0xFF, INVERT ? 0x00 : 0xFF},
        [INK] = {INVERT ? 0xFF : 0x00, INVERT ? 0xFF : 0x00, INVERT ? 0xFF : 0x00},
        [RED_INK] = {0x00, 0x00, 0xFF},
    };
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++) {
            memcpy(bgr, col[get(x, y)], 3);
            bgr += 3;
        }
}

static void epd_write_rect(int x1, int y1, int x2, int y2, const uint8_t *bgr) {
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++, bgr += 3)
            put(x, y, shade(((uint32_t) bgr[2] << 16) | (bgr[1] << 8) | bgr[0]));
    changed();
}

static void epd_scroll(int lines, uint32_t bg) {
    int s = shade(bg);
    if (lines > 0) {
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) put(x, y, y + lines < H ? get(x, y + lines) : s);
    } else {
        lines = -lines;
        for (int y = H - 1; y >= 0; y--)
            for (int x = 0; x < W; x++) put(x, y, y - lines >= 0 ? get(x, y - lines) : s);
    }
    changed();
}

static void ram(uint8_t reg, const uint8_t *plane) {
    static const uint8_t zero[2] = {0, 0};
    cmd1(0x4E, 0);
    cmd(0x4F, zero, 2);
    cmd(reg, plane, PLANE);
}

static void window(void) {
    const uint8_t gates[3] = {(W - 1) & 0xFF, (W - 1) >> 8, 0};
    const uint8_t xs[2] = {0, ROW_BYTES - 1};
    const uint8_t ys[4] = {0, 0, (W - 1) & 0xFF, (W - 1) >> 8};
    cmd(0x01, gates, 3);          /* 296 gate lines */
    cmd1(0x11, 0x03);             /* X+, Y+ */
    cmd(0x44, xs, 2);
    cmd(0x45, ys, 4);
}

static void start_full(void) {
    static const uint8_t upd[2] = {0x00, 0x80};
    dbus_reset();
    wait_idle();
    cmd(0x12, NULL, 0);           /* software reset */
    dbus_delay_ms(2);
    wait_idle();
    window();
    cmd1(0x3C, 0x05);             /* white border */
    cmd(0x21, upd, 2);
    cmd1(0x18, 0x80);             /* internal temperature sensor */
    wait_idle();
    ram(0x24, bw);
    ram(0x26, rd);
    cmd1(0x22, 0xF7);
    cmd(0x20, NULL, 0);
    memcpy(shown, bw, PLANE);
    asleep = false;
    refreshing = refresh_full = true;
    drawn_once = true;
    partials = 0;
}

static void start_partial(void) {
    if (asleep) {
        dbus_reset();
        wait_idle();
        asleep = false;
    }
    window();
    cmd(0x32, LUT_PARTIAL, 153);
    cmd(0x3F, LUT_PARTIAL + 153, 1);
    cmd(0x03, LUT_PARTIAL + 154, 1);
    cmd(0x04, LUT_PARTIAL + 155, 3);
    cmd(0x2C, LUT_PARTIAL + 158, 1);
    cmd1(0x3C, 0x80);
    cmd1(0x22, 0xC0);             /* clock and analog on */
    cmd(0x20, NULL, 0);
    wait_idle();
    ram(0x26, shown);             /* old image: picks each pixel's waveform */
    ram(0x24, bw);                /* new image */
    cmd1(0x22, 0x0F);             /* display mode 2 with the loaded LUT */
    cmd(0x20, NULL, 0);
    memcpy(shown, bw, PLANE);
    refreshing = true;
    refresh_full = false;
    partials++;
}

static void epd_flush(void) {
    if (refreshing) {
        if (dbus_busy()) return;
        refreshing = false;
        if (refresh_full) {
            cmd1(0x10, 0x01);     /* deep sleep keeps the image */
            asleep = true;
        }
    }
    if (dirty) {
        dirty = false;
        if (drawn_once) start_partial();
        else start_full();
    } else if (partials && dbus_millis() - last_change > FULL_AFTER_MS) {
        start_full();
    }
}

static void epd_init(display_driver_t *self) {
    self->width = W;
    self->height = H;
    has_red = (self->caps & DISPLAY_CAP_RED) != 0;
    dbus_init();
    memset(bw, 0xFF, PLANE);
    memset(rd, 0x00, PLANE);
    changed();
}

display_driver_t display_ssd1680 = {
    .name = "SSD1680 2.9\" e-paper",
    .caps = DISPLAY_CAP_BUFFERED | DISPLAY_CAP_MONO | DISPLAY_CAP_RED,
    .init = epd_init,
    .fill_rect = epd_fill_rect,
    .draw_bitmap = epd_draw_bitmap,
    .read_rect = epd_read_rect,
    .write_rect = epd_write_rect,
    .scroll = epd_scroll,
    .flush = epd_flush,
};
