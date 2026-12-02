#ifndef COYOTE_DISPLAY_BUS_H
#define COYOTE_DISPLAY_BUS_H

/*
 * A 4-wire SPI display bus (clock, data, D/C, reset) that one or more panels
 * share, each with its own chip select.  Drivers for panels on such a bus
 * (ssd1680.c, st7789.c) talk through this; the platform implements it
 * (esp32/main/display_bus_esp32.c on the ZQ-4400 board).
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum { DBUS_EPD, DBUS_LCD } dbus_panel_t;

void dbus_init(void);
/* A command byte (D/C low), then its parameters (D/C high). */
void dbus_command(dbus_panel_t panel, uint8_t cmd, const uint8_t *data, size_t len);
/* Pulse the shared reset line: resets every panel on the bus. */
void dbus_reset(void);
/* The e-paper's BUSY line (high while it works). */
bool dbus_busy(void);
void dbus_delay_ms(uint32_t ms);
uint32_t dbus_millis(void);

#endif
