/* Fonts, text, clipping and scrolling, for any display driver (gfx/display.h). */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

#include "gfx/gfx.h"
#include "gfx/display.h"
#include "platform/platform.h"

#include "fonts/font1.h"
static const unsigned char *MainFont = (const unsigned char *) font1;

#include "fonts/battery.h"
static const unsigned char *BatteryFont = (const unsigned char *) battery;

static display_driver_t *drv;
static int gui_fcolour;
static int gui_bcolour;
static short current_x = 0, current_y = 0; /* where the next character goes */
static short gui_font_width, gui_font_height;
static short hres = 0;
static short vres = 0;
static char s_height;
static char s_width;
int lcd_char_pos = 0;

int gfx_width(void) { return hres; }
int gfx_height(void) { return vres; }
unsigned gfx_caps(void) { return drv ? drv->caps : 0; }

void gfx_flush(void) {
    if (drv && drv->flush) drv->flush();
}

static void set_font(void) {
    gui_font_width = MainFont[0];
    gui_font_height = MainFont[1];
    s_height = vres / gui_font_height;
    s_width = hres / gui_font_width;
}

void set_current_y(int y) { current_y = y; }
void set_current_x(int x) { current_x = x; }

void lcd_set_text_color(int fc, int bc) {
    gui_fcolour = fc;
    gui_bcolour = bc;
}

/* Orders the corners and keeps them on the screen. */
static void clip(int *x1, int *y1, int *x2, int *y2) {
    int t;
    if (*x2 <= *x1) { t = *x1; *x1 = *x2; *x2 = t; }
    if (*y2 <= *y1) { t = *y1; *y1 = *y2; *y2 = t; }
    if (*x1 < 0) *x1 = 0;
    if (*x1 >= hres) *x1 = hres - 1;
    if (*x2 < 0) *x2 = 0;
    if (*x2 >= hres) *x2 = hres - 1;
    if (*y1 < 0) *y1 = 0;
    if (*y1 >= vres) *y1 = vres - 1;
    if (*y2 < 0) *y2 = 0;
    if (*y2 >= vres) *y2 = vres - 1;
}

void read_buffer_spi(int x1, int y1, int x2, int y2, unsigned char *p) {
    clip(&x1, &y1, &x2, &y2);
    if (drv->read_rect) {
        drv->read_rect(x1, y1, x2, y2, p);
    } else {
        int n = (x2 - x1 + 1) * (y2 - y1 + 1) * 3;
        for (int i = 0; i < n; i++) p[i] = 0;
    }
}

static void draw_buffer(int x1, int y1, int x2, int y2, const unsigned char *p) {
    clip(&x1, &y1, &x2, &y2);
    if (drv->write_rect) drv->write_rect(x1, y1, x2, y2, p);
}

void draw_bitmap_spi(int x1, int y1, int width, int height, float scale, int fc, int bc, unsigned char *bitmap) {
    if (x1 >= hres || y1 >= vres || x1 + (int)(width * scale) < 0 || y1 + (int)(height * scale) < 0) return;
    drv->draw_bitmap(x1, y1, width, height, scale, fc, bc, bitmap);
}

void spi_draw_pixel(uint16_t x, uint16_t y, uint32_t color) {
    if (x >= hres || y >= vres) return;
    drv->fill_rect(x, y, x, y, color);
}

void draw_rect_spi(int x1, int y1, int x2, int y2, int c) {
    if (x1 == x2 && y1 == y2) {
        if (x1 < 0 || x1 >= hres || y1 < 0 || y1 >= vres) return;
    } else {
        clip(&x1, &y1, &x2, &y2);
    }
    drv->fill_rect(x1, y1, x2, y2, c);
}

static void print_glyph(int fc, int bc, char c, int x, int y) {
    const unsigned char *fp = MainFont;
    int height = fp[1], width = fp[0];

    if (c >= fp[2] && c < fp[2] + fp[3]) {
        const unsigned char *p = fp + 4 + (int) (((c - fp[2]) * height * width) / 8);
        draw_bitmap_spi(x, y, width, height, 1, fc, bc, (unsigned char *) p);
    } else {
        draw_rect_spi(x, y, x + width, y + height, bc);
    }
}

void lcd_print_char(int fc, int bc, char c, int orientation) {
    print_glyph(fc, bc, c, current_x, current_y);
    if (orientation == ORIENT_NORMAL) current_x += MainFont[0];
}

void lcd_print_char_at(int fc, int bc, char c, int orientation, int x, int y) {
    (void) orientation;
    print_glyph(fc, bc, c, x, y);   /* leaves current_x and current_y alone */
}

void lcd_print_battery(int c) {
    const unsigned char *fp = BatteryFont;
    int height = fp[1], width = fp[0];
    const unsigned char *p = fp + 4 + ((c * fp[1] * fp[2]) / 8);
    draw_bitmap_spi(hres - width, 0, width, height, 0.8, gui_fcolour, gui_bcolour, (unsigned char *) p);
}

static void scroll_lcd(int lines) {
    if (lines == 0) return;
    if (drv->scroll) { drv->scroll(lines, gui_bcolour); return; }

    unsigned char *row = malloc((size_t) hres * 3);
    if (row == NULL) return;
    if (lines >= 0) {
        for (int i = 0; i < vres - lines; i++) {
            read_buffer_spi(0, i + lines, hres - 1, i + lines, row);
            draw_buffer(0, i, hres - 1, i, row);
        }
        draw_rect_spi(0, vres - lines, hres - 1, vres - 1, gui_bcolour); /* clear the rows scrolled in */
    } else {
        lines = -lines;
        for (int i = vres - 1; i >= lines; i--) {
            read_buffer_spi(0, i - lines, hres - 1, i - lines, row);
            draw_buffer(0, i, hres - 1, i, row);
        }
        draw_rect_spi(0, 0, hres - 1, lines - 1, gui_bcolour);
    }
    free(row);
}

static void display_put_c(char c) {
    /* a printable character that would run off the right-hand end starts a new line */
    if (c >= MainFont[2] && c < MainFont[2] + MainFont[3]) {
        if (current_x + gui_font_width > hres) {
            display_put_c('\r');
            display_put_c('\n');
        }
    }

    switch (c) {
        case '\b':
            current_x -= gui_font_width;
            if (current_x < 0) {  /* to the end of the line above */
                current_y -= gui_font_height;
                if (current_y < 0) current_y = 0;
                current_x = (s_width - 1) * gui_font_width;
            }
            return;
        case '\r':
            current_x = 0;
            return;
        case '\n':
            current_x = 0;
            current_y += gui_font_height;
            if (current_y + gui_font_height >= vres) {
                scroll_lcd(current_y + gui_font_height - vres);
                current_y -= (current_y + gui_font_height - vres);
            }
            return;
        case '\t':
            do {
                display_put_c(' ');
            } while ((current_x / gui_font_width) % 2);
            return;
    }
    lcd_print_char(gui_fcolour, gui_bcolour, c, ORIENT_NORMAL);
}

char lcd_put_char(char c, int flush) {
    (void) flush;
    lcd_putc(0, c);
    if (isprint((unsigned char) c)) lcd_char_pos++;
    if (c == '\r') lcd_char_pos = 1;
    return c;
}

void lcd_print_string(char *s) {
    while (*s) {
        lcd_put_char(*s, s[1] == '\0');
        s++;
    }
    fflush(stdout);
}

void lcd_clear(void) {
    draw_rect_spi(0, 0, hres - 1, vres - 1, BLACK);
}

void lcd_putc(uint8_t devn, uint8_t c) {
    (void) devn;
    display_put_c(c);
}

int lcd_getc(uint8_t devn) {
    (void) devn;
    gfx_flush();    /* waiting for a key: show what has been drawn */
    return plat_keyboard_getc();
}

void lcd_init(void) {
    drv = plat_display();
    drv->init(drv);
    hres = drv->width;
    vres = drv->height;
    set_font();
    gui_fcolour = GREEN;
    gui_bcolour = BLACK;
}

void gfx_bitmap_by_runs(display_driver_t *d, int x1, int y1, int width, int height, float scale,
                        uint32_t fg, uint32_t bg, const uint8_t *bitmap) {
    int sw = (int)(width * scale), sh = (int)(height * scale);
    int xs = x1 < 0 ? 0 : x1, ys = y1 < 0 ? 0 : y1;
    int xe = (x1 + sw - 1) >= d->width ? d->width - 1 : x1 + sw - 1;
    int ye = (y1 + sh - 1) >= d->height ? d->height - 1 : y1 + sh - 1;

    for (int y = ys; y <= ye; y++) {
        int src_y = (int)((y - y1) / scale);
        if (src_y >= height) src_y = height - 1;
        int run_start = xs, run_on = -1;
        for (int x = xs; x <= xe + 1; x++) {
            int on = -2;
            if (x <= xe) {
                int src_x = (int)((x - x1) / scale);
                if (src_x >= width) src_x = width - 1;
                int bit = src_y * width + src_x;
                on = (bitmap[bit / 8] >> (7 - bit % 8)) & 1;
            }
            if (on != run_on) {
                if (run_on >= 0) d->fill_rect(run_start, y, x - 1, y, run_on ? fg : bg);
                run_start = x;
                run_on = on;
            }
        }
    }
}
