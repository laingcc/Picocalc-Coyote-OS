#ifndef COYOTE_PLATFORM_H
#define COYOTE_PLATFORM_H

/*
 * What the shared firmware needs from the device it runs on.
 *
 * One implementation per target: platform/pico/ for the PicoCalc and
 * esp32/main/ for the ZQ-4400 keyboard board.  Nothing outside those
 * directories includes an SDK header for these things.
 */

#include <stdbool.h>
#include <stdint.h>

/* The firmware's entry point (main.c); the platform's own main calls it. */
void coyote_main(void);

/* Clocks and the console: first thing, before any other call here. */
void plat_init(void);

/* Milliseconds since boot.  Wraps after about 49 days. */
uint32_t plat_millis(void);
void plat_sleep_ms(uint32_t ms);
/* Called on every pass of a busy-wait loop. */
void plat_idle(void);
/* Restart into the firmware loader (UF2 drive on the Pico, ROM USB on the ESP32). */
void plat_reboot_to_bootloader(void);

void plat_keyboard_init(void);
/* The next key as a code from keyboard_definition.h; KEY_NONE (or -1) when none. */
int plat_keyboard_getc(void);
/* The last key's raw scan code, for the Bluetooth keyboard mode. */
int plat_keyboard_raw_key(void);

/* The display driver for this device (drivers/display/displays.h). */
struct display_driver *plat_display(void);

/* Mount the filesystem at "/".  False leaves it unmounted (never formats a card). */
bool plat_fs_init(void);
/* Hand the storage to a computer as a USB drive until Esc; returns when done. */
void plat_usb_disk_mode(void);

#endif
