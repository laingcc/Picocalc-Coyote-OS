/* platform.h for the PicoCalc (RP2040 / RP2350 and the Pico SDK). */

#include "platform/platform.h"

#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/clocks.h"
#include "i2ckbd.h"
#include "drivers/display/displays.h"

int main(void) {
    coyote_main();
    return 0;
}

void plat_init(void) {
    set_sys_clock_khz(133000, true);
    stdio_init_all();
    uart_init(uart0, 115200);
    uart_set_format(uart0, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(uart0, false);
}

uint32_t plat_millis(void) { return to_ms_since_boot(get_absolute_time()); }
void plat_sleep_ms(uint32_t ms) { sleep_ms(ms); }
void plat_idle(void) { tight_loop_contents(); }
void plat_reboot_to_bootloader(void) { reset_usb_boot(1, 0); }

void plat_keyboard_init(void) { init_i2c_kbd(); }
int plat_keyboard_getc(void) { return read_i2c_kbd(); }
int plat_keyboard_raw_key(void) { return i2ckbd_raw_key(); }

struct display_driver *plat_display(void) { return &display_ili9488_picocalc; }
