#ifndef COYOTE_DISPLAY_H
#define COYOTE_DISPLAY_H

/*
 * One display controller.  gfx/gfx.c does fonts, text and clipping and calls
 * these; a driver only puts pixels on its panel.  The platform picks the
 * driver (plat_display() in platform/platform.h).
 *
 * Coordinates reaching a driver are already clipped to the screen and ordered
 * (x1 <= x2, y1 <= y2, inclusive), except draw_bitmap, whose image may hang
 * off any edge.  Colours are 0xRRGGBB (RGB() in gfx.h); a driver maps them to
 * what its panel can show.
 */

#include <stdint.h>

/* The panel keeps what is drawn in a buffer and shows it on flush(). */
#define DISPLAY_CAP_BUFFERED  0x01
/* Can show only black and white (and red, with DISPLAY_CAP_RED). */
#define DISPLAY_CAP_MONO      0x02
#define DISPLAY_CAP_RED       0x04

typedef struct display_driver {
    const char *name;
    int width, height;          /* filled in by init() */
    unsigned caps;

    void (*init)(struct display_driver *self);
    void (*fill_rect)(int x1, int y1, int x2, int y2, uint32_t rgb);
    /* A 1-bit image, rows packed MSB first, drawn scale times its size: set bits
     * in fg, clear bits in bg. */
    void (*draw_bitmap)(int x, int y, int w, int h, float scale,
                        uint32_t fg, uint32_t bg, const uint8_t *bits);
    /* Pixels as 3 bytes each, blue, green, red (the order of a .BMP row).
     * Both optional: without read_rect, screenshots and scrolling read black. */
    void (*read_rect)(int x1, int y1, int x2, int y2, uint8_t *bgr);
    void (*write_rect)(int x1, int y1, int x2, int y2, const uint8_t *bgr);
    /* Optional: move the whole screen up (lines > 0) or down, filling with bg.
     * Without it, gfx scrolls with read_rect and write_rect. */
    void (*scroll)(int lines, uint32_t bg);
    /* Optional: show what has been drawn.  Called often, whenever the firmware
     * waits for a key; a driver decides itself whether there is anything to do. */
    void (*flush)(void);
} display_driver_t;

/* Draws a bitmap one fill_rect per run of same-coloured pixels: for drivers
 * whose fill_rect is cheap (a framebuffer). */
void gfx_bitmap_by_runs(display_driver_t *d, int x, int y, int w, int h, float scale,
                        uint32_t fg, uint32_t bg, const uint8_t *bits);

#endif
