/*
 * The PicoCalc's 320 x 320 ILI9488 LCD on the Pico's SPI1: 18-bit colour,
 * drawn straight to the panel (nothing buffered).  This is the controller half
 * of the old lcdspi.c, unchanged in what it sends.
 */

#include <stdarg.h>
#include <stdint.h>

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "gfx/display.h"
#include "drivers/display/displays.h"

#define LCD_SPI_SPEED   25000000
#define Pico_LCD_SPI_MOD spi1
#define Pico_LCD_SCK 10
#define Pico_LCD_TX  11 /* MOSI */
#define Pico_LCD_RX  12 /* MISO */
#define Pico_LCD_CS  13
#define Pico_LCD_DC  14
#define Pico_LCD_RST 15

#define HRES 320
#define VRES 320

#define TFT_SLPOUT 0x11
#define TFT_INVON 0x21
#define TFT_DISPON 0x29
#define TFT_MADCTL 0x36
#define ILI9341_MEMCONTROL  0x36
#define ILI9341_MADCTL_MX   0x40
#define ILI9341_MADCTL_BGR  0x08
#define ILI9341_COLADDRSET  0x2A
#define ILI9341_PAGEADDRSET 0x2B
#define ILI9341_MEMORYWRITE 0x2C
#define ILI9341_RAMRD       0x2E
#define ILI9341_Portrait    ILI9341_MADCTL_MX | ILI9341_MADCTL_BGR

static unsigned char lcd_buffer[HRES * 3];

static void __not_in_flash_func(spi_write_fast)(spi_inst_t *spi, const uint8_t *src, size_t len) {
    /* Write to TX FIFO whilst ignoring RX, then clean up afterward. When RX
     * is full, PL022 inhibits RX pushes, and sets a sticky flag on
     * push-on-full, but continues shifting. Safe if SSPIMSC_RORIM is not set. */
    for (size_t i = 0; i < len; ++i) {
        while (!spi_is_writable(spi))
            tight_loop_contents();
        spi_get_hw(spi)->dr = (uint32_t) src[i];
    }
}

static void __not_in_flash_func(spi_finish)(spi_inst_t *spi) {
    /* Drain RX FIFO, then wait for shifting to finish (which may be *after*
     * TX FIFO drains), then drain RX FIFO again */
    while (spi_is_readable(spi))
        (void) spi_get_hw(spi)->dr;
    while (spi_get_hw(spi)->sr & SPI_SSPSR_BSY_BITS)
        tight_loop_contents();
    while (spi_is_readable(spi))
        (void) spi_get_hw(spi)->dr;
    /* Don't leave overrun flag set */
    spi_get_hw(spi)->icr = SPI_SSPICR_RORIC_BITS;
}

static void hw_read_spi(unsigned char *buff, int cnt) {
    spi_read_blocking(Pico_LCD_SPI_MOD, 0xff, buff, cnt);
}

static void hw_send_spi(const unsigned char *buff, int cnt) {
    spi_write_blocking(Pico_LCD_SPI_MOD, buff, cnt);
}

static void lcd_spi_raise_cs(void) { gpio_put(Pico_LCD_CS, 1); }
static void lcd_spi_lower_cs(void) { gpio_put(Pico_LCD_CS, 0); }

static void spi_write_data(unsigned char data) {
    gpio_put(Pico_LCD_DC, 1);
    lcd_spi_lower_cs();
    hw_send_spi(&data, 1);
    lcd_spi_raise_cs();
}

static void spi_write_command(unsigned char data) {
    gpio_put(Pico_LCD_DC, 0);
    gpio_put(Pico_LCD_CS, 0);
    spi_write_blocking(Pico_LCD_SPI_MOD, &data, 1);
    gpio_put(Pico_LCD_CS, 1);
}

static void spi_write_cd(unsigned char command, int data, ...) {
    va_list ap;
    va_start(ap, data);
    spi_write_command(command);
    for (int i = 0; i < data; i++) spi_write_data((char) va_arg(ap, int));
    va_end(ap);
}

static void define_region_spi(int xstart, int ystart, int xend, int yend, int rw) {
    unsigned char coord[4];
    lcd_spi_lower_cs();
    gpio_put(Pico_LCD_DC, 0);
    hw_send_spi(&(uint8_t) {ILI9341_COLADDRSET}, 1);
    gpio_put(Pico_LCD_DC, 1);
    coord[0] = xstart >> 8;
    coord[1] = xstart;
    coord[2] = xend >> 8;
    coord[3] = xend;
    hw_send_spi(coord, 4);
    gpio_put(Pico_LCD_DC, 0);
    hw_send_spi(&(uint8_t) {ILI9341_PAGEADDRSET}, 1);
    gpio_put(Pico_LCD_DC, 1);
    coord[0] = ystart >> 8;
    coord[1] = ystart;
    coord[2] = yend >> 8;
    coord[3] = yend;
    hw_send_spi(coord, 4);
    gpio_put(Pico_LCD_DC, 0);
    hw_send_spi(&(uint8_t) {rw ? ILI9341_MEMORYWRITE : ILI9341_RAMRD}, 1);
    gpio_put(Pico_LCD_DC, 1);
}

static void ili_read_rect(int x1, int y1, int x2, int y2, uint8_t *p) {
    int r, N = (x2 - x1 + 1) * (y2 - y1 + 1) * 3;
    unsigned char h, l;

    define_region_spi(x1, y1, x2, y2, 0);
    spi_set_baudrate(Pico_LCD_SPI_MOD, 6000000);
    hw_read_spi((uint8_t *) p, 1);          /* dummy byte */
    hw_read_spi((uint8_t *) p, N);
    gpio_put(Pico_LCD_DC, 0);
    lcd_spi_raise_cs();
    spi_set_baudrate(Pico_LCD_SPI_MOD, LCD_SPI_SPEED);

    for (r = 0; N; r += 3, N -= 3) {        /* R G B -> B G R */
        h = p[r + 2];
        l = p[r];
        p[r] = h;
        p[r + 2] = l;
    }
}

static void ili_write_rect(int x1, int y1, int x2, int y2, const uint8_t *p) {
    unsigned char q[3];
    int i = (x2 - x1 + 1) * (y2 - y1 + 1);
    define_region_spi(x1, y1, x2, y2, 1);
    while (i--) {
        q[2] = *p++;        /* B G R -> R G B */
        q[1] = *p++;
        q[0] = *p++;
        hw_send_spi(q, 3);
    }
    lcd_spi_raise_cs();
}

static void ili_draw_bitmap(int x1, int y1, int width, int height, float scale,
                            uint32_t fc, uint32_t bc, const uint8_t *bitmap) {
    uint8_t f[3], b[3];
    int scaled_width = (int)(width * scale);
    int scaled_height = (int)(height * scale);
    /* the part of the bitmap that is on the screen */
    int XStart = x1 < 0 ? 0 : x1;
    int XEnd = (x1 + scaled_width - 1) >= HRES ? HRES - 1 : (x1 + scaled_width - 1);
    int YStart = y1 < 0 ? 0 : y1;
    int YEnd = (y1 + scaled_height - 1) >= VRES ? VRES - 1 : (y1 + scaled_height - 1);

    f[0] = (fc >> 16); f[1] = (fc >> 8) & 0xFF; f[2] = (fc & 0xFF);
    b[0] = (bc >> 16); b[1] = (bc >> 8) & 0xFF; b[2] = (bc & 0xFF);

    define_region_spi(XStart, YStart, XEnd, YEnd, 1);
    for (int y = YStart; y <= YEnd; y++) {
        int src_y = (int)((y - y1) / scale);
        if (src_y >= height) src_y = height - 1;
        for (int x = XStart; x <= XEnd; x++) {
            int src_x = (int)((x - x1) / scale);
            if (src_x >= width) src_x = width - 1;
            int bit_idx = (src_y * width) + src_x;
            hw_send_spi(((bitmap[bit_idx / 8] >> (7 - bit_idx % 8)) & 1) ? f : b, 3);
        }
    }
    lcd_spi_raise_cs();
}

static void ili_fill_rect(int x1, int y1, int x2, int y2, uint32_t c) {
    int i = (x2 - x1 + 1) * 3;
    define_region_spi(x1, y1, x2, y2, 1);
    for (int t = 0; t < i; t += 3) {
        lcd_buffer[t] = (c >> 16);
        lcd_buffer[t + 1] = (c >> 8) & 0xFF;
        lcd_buffer[t + 2] = (c & 0xFF);
    }
    for (int y = y1; y <= y2; y++) spi_write_fast(Pico_LCD_SPI_MOD, lcd_buffer, i);
    spi_finish(Pico_LCD_SPI_MOD);
    lcd_spi_raise_cs();
}

/* important for reading the LCD's memory */
static void reset_controller(void) {
    gpio_put(Pico_LCD_RST, 1);
    sleep_us(10000);
    gpio_put(Pico_LCD_RST, 0);
    sleep_us(10000);
    gpio_put(Pico_LCD_RST, 1);
    sleep_us(200000);
}

static void lcd_spi_init(void) {
    gpio_init(Pico_LCD_SCK);
    gpio_init(Pico_LCD_TX);
    gpio_init(Pico_LCD_RX);
    gpio_init(Pico_LCD_CS);
    gpio_init(Pico_LCD_DC);
    gpio_init(Pico_LCD_RST);

    gpio_set_dir(Pico_LCD_SCK, GPIO_OUT);
    gpio_set_dir(Pico_LCD_TX, GPIO_OUT);
    gpio_set_dir(Pico_LCD_CS, GPIO_OUT);
    gpio_set_dir(Pico_LCD_DC, GPIO_OUT);
    gpio_set_dir(Pico_LCD_RST, GPIO_OUT);

    spi_init(Pico_LCD_SPI_MOD, LCD_SPI_SPEED);
    gpio_set_function(Pico_LCD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(Pico_LCD_TX, GPIO_FUNC_SPI);
    gpio_set_function(Pico_LCD_RX, GPIO_FUNC_SPI);
    gpio_set_input_hysteresis_enabled(Pico_LCD_RX, true);

    gpio_put(Pico_LCD_CS, 1);
    gpio_put(Pico_LCD_RST, 1);
}

static void ili_init(display_driver_t *self) {
    static const uint8_t gamma_p[] = {0x00, 0x03, 0x09, 0x08, 0x16, 0x0A, 0x3F, 0x78,
                                      0x4C, 0x09, 0x0A, 0x08, 0x16, 0x1A, 0x0F};
    static const uint8_t gamma_n[] = {0x00, 0x16, 0x19, 0x03, 0x0F, 0x05, 0x32, 0x45,
                                      0x46, 0x04, 0x0E, 0x0D, 0x35, 0x37, 0x0F};
    self->width = HRES;
    self->height = VRES;
    lcd_spi_init();
    reset_controller();

    spi_write_command(0xE0); /* Positive Gamma Control */
    for (unsigned i = 0; i < sizeof gamma_p; i++) spi_write_data(gamma_p[i]);
    spi_write_command(0xE1); /* Negative Gamma Control */
    for (unsigned i = 0; i < sizeof gamma_n; i++) spi_write_data(gamma_n[i]);
    spi_write_cd(0xC0, 2, 0x17, 0x15);          /* Power Control 1 */
    spi_write_cd(0xC1, 1, 0x41);                /* Power Control 2 */
    spi_write_cd(0xC5, 3, 0x00, 0x12, 0x80);    /* VCOM Control */
    spi_write_cd(TFT_MADCTL, 1, 0x48);          /* Memory Access Control: MX, BGR */
    spi_write_cd(0x3A, 1, 0x66);                /* 18 bit colour for SPI */
    spi_write_cd(0xB0, 1, 0x00);                /* Interface Mode Control */
    spi_write_cd(0xB1, 1, 0xA0);                /* Frame Rate Control */
    spi_write_command(TFT_INVON);
    spi_write_cd(0xB4, 1, 0x02);                /* Display Inversion Control */
    spi_write_cd(0xB6, 3, 0x02, 0x02, 0x3B);    /* Display Function Control */
    spi_write_cd(0xB7, 1, 0xC6);                /* Entry Mode Set */
    spi_write_cd(0xE9, 1, 0x00);
    spi_write_cd(0xF7, 4, 0xA9, 0x51, 0x2C, 0x82); /* Adjust Control 3 */
    spi_write_command(TFT_SLPOUT);
    sleep_ms(120);
    spi_write_command(TFT_DISPON);
    sleep_ms(120);
    spi_write_command(TFT_MADCTL);
    spi_write_cd(ILI9341_MEMCONTROL, 1, ILI9341_Portrait);
}

display_driver_t display_ili9488_picocalc = {
    .name = "ILI9488 (PicoCalc)",
    .init = ili_init,
    .fill_rect = ili_fill_rect,
    .draw_bitmap = ili_draw_bitmap,
    .read_rect = ili_read_rect,
    .write_rect = ili_write_rect,
};
