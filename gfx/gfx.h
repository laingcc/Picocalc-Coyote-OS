#ifndef COYOTE_GFX_H
#define COYOTE_GFX_H

/*
 * Text and drawing for every screen.  The names are the ones the PicoCalc's
 * lcdspi library used, so the UI code is unchanged; what reaches a panel goes
 * through its driver (gfx/display.h).
 */

#include <stdint.h>

/* The screen's size, from its driver. */
int gfx_width(void);
int gfx_height(void);
unsigned gfx_caps(void);
#define LCD_WIDTH  (gfx_width())
#define LCD_HEIGHT (gfx_height())
/* The largest screen any driver has: for sizing buffers at compile time. */
#define GFX_MAX_WIDTH  320
#define GFX_MAX_HEIGHT 320

/* Show what has been drawn, on a display that buffers it.  lcd_getc() does
 * this, so code that waits for keys needs no calls of its own. */
void gfx_flush(void);

#define ORIENT_NORMAL       0

#define RGB(red, green, blue) (unsigned int) (((red & 0b11111111) << 16) | ((green  & 0b11111111) << 8) | (blue & 0b11111111))
#define WHITE               RGB(255,  255,  255)
#define YELLOW              RGB(255,  255,    0)
#define LILAC               RGB(255,  128,  255)
#define BROWN               RGB(255,  128,    0)
#define FUCHSIA             RGB(255,  64,   255)
#define RUST                RGB(255,  64,     0)
#define MAGENTA             RGB(255,  0,    255)
#define RED                 RGB(255,  0,      0)
#define CYAN                RGB(0,    255,  255)
#define GREEN               RGB(0,    255,    0)
#define CERULEAN            RGB(0,    128,  255)
#define MIDGREEN            RGB(0,    128,    0)
#define COBALT              RGB(0,    64,   255)
#define MYRTLE              RGB(0,    64,     0)
#define BLUE                RGB(0,    0,    255)
#define BLACK               RGB(0,    0,      0)
#define GRAY                RGB(128,  128,    128)
#define LITEGRAY            RGB(210,  210,    210)
#define ORANGE              RGB(0xff, 0xA5,   0)
#define PINK                RGB(0xFF, 0xA0,   0xAB)
#define GOLD                RGB(0xFF, 0xD7,   0x00)
#define SALMON              RGB(0xFA, 0x80,   0x72)
#define BEIGE               RGB(0xF5, 0xF5,   0xDC)

void read_buffer_spi(int x1, int y1, int x2, int y2, unsigned char *p);
void draw_rect_spi(int x1, int y1, int x2, int y2, int c);
void draw_bitmap_spi(int x1, int y1, int width, int height, float scale, int fc, int bc, unsigned char *bitmap);
void spi_draw_pixel(uint16_t x, uint16_t y, uint32_t color);

void lcd_putc(uint8_t devn, uint8_t c);
int  lcd_getc(uint8_t devn);
char lcd_put_char(char c, int flush);
void lcd_print_char(int fc, int bc, char c, int orientation);
void lcd_print_char_at(int fc, int bc, char c, int orientation, int x, int y);
void lcd_print_string(char *s);
void lcd_print_battery(int c);

void lcd_init(void);
void lcd_clear(void);

void set_current_y(int y);
void set_current_x(int x);
void lcd_set_text_color(int fc, int bc);

#endif
