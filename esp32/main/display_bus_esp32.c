/* display_bus.h on the ZQ-4400 board: SPI2 on the J4 pads, both panels' CS by hand. */

#include "drivers/display/display_bus.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "board.h"

#define SPI_HZ     (10 * 1000 * 1000)    /* the SSD1680 takes 20 MHz writes; 10 is safe on wires */
#define CHUNK      4092                  /* bytes per SPI transaction */

static spi_device_handle_t dev;
static bool ready;

static int cs_gpio(dbus_panel_t p) { return p == DBUS_EPD ? ZQ_EPD_CS : ZQ_LCD_CS; }

void dbus_init(void) {
    if (ready) return;
    const gpio_num_t outs[] = {ZQ_EPD_CS, ZQ_LCD_CS, ZQ_DISP_DC, ZQ_DISP_RST};
    for (unsigned i = 0; i < sizeof outs / sizeof outs[0]; i++) {
        gpio_reset_pin(outs[i]);
        gpio_set_direction(outs[i], GPIO_MODE_OUTPUT);
        gpio_set_level(outs[i], 1);         /* both CS idle, not in reset */
    }
    gpio_reset_pin(ZQ_EPD_BUSY);
    gpio_set_direction(ZQ_EPD_BUSY, GPIO_MODE_INPUT);

    spi_bus_config_t bus = {
        .sclk_io_num = ZQ_DISP_SCK, .mosi_io_num = ZQ_DISP_MOSI, .miso_io_num = -1,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = CHUNK,
    };
    spi_device_interface_config_t cfg = {
        .clock_speed_hz = SPI_HZ, .mode = 0, .spics_io_num = -1, .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &cfg, &dev));
    ready = true;
}

static void send(const uint8_t *data, size_t len) {
    while (len) {
        size_t n = len > CHUNK ? CHUNK : len;
        spi_transaction_t t = {.length = n * 8, .tx_buffer = data};
        ESP_ERROR_CHECK(spi_device_polling_transmit(dev, &t));
        data += n;
        len -= n;
    }
}

void dbus_command(dbus_panel_t panel, uint8_t cmd, const uint8_t *data, size_t len) {
    int cs = cs_gpio(panel);
    gpio_set_level(cs, 0);
    gpio_set_level(ZQ_DISP_DC, 0);
    send(&cmd, 1);
    if (len) {
        gpio_set_level(ZQ_DISP_DC, 1);
        send(data, len);
    }
    gpio_set_level(cs, 1);
}

void dbus_reset(void) {
    gpio_set_level(ZQ_DISP_RST, 0);
    dbus_delay_ms(10);
    gpio_set_level(ZQ_DISP_RST, 1);
    dbus_delay_ms(10);
}

bool dbus_busy(void) { return gpio_get_level(ZQ_EPD_BUSY) == 1; }

void dbus_delay_ms(uint32_t ms) {
    TickType_t t = pdMS_TO_TICKS(ms);
    vTaskDelay(t ? t : 1);
}

uint32_t dbus_millis(void) { return (uint32_t) (esp_timer_get_time() / 1000); }
