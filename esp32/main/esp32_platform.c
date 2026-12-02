/* platform.h for the ZQ-4400 keyboard board (ESP32-S3, ESP-IDF). */

#include "platform/platform.h"

#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/rtc_cntl_reg.h"
#include "drivers/display/displays.h"
#include "UI/ui.h"

void keyboard_zq4400_start(void);
int keyboard_zq4400_getc(void);
int keyboard_zq4400_raw_key(void);

void app_main(void) {
    coyote_main();
}

void plat_init(void) {}     /* the console is up already, on the native USB port */

uint32_t plat_millis(void) { return (uint32_t) (esp_timer_get_time() / 1000); }

void plat_sleep_ms(uint32_t ms) {
    TickType_t t = pdMS_TO_TICKS(ms);
    vTaskDelay(t ? t : 1);
}

void plat_idle(void) { taskYIELD(); }

void plat_reboot_to_bootloader(void) {
    /* Restart into the ROM's USB download mode, where esptool can flash it. */
    REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

void plat_keyboard_init(void) { keyboard_zq4400_start(); }
int plat_keyboard_getc(void) { return keyboard_zq4400_getc(); }
int plat_keyboard_raw_key(void) { return keyboard_zq4400_raw_key(); }

struct display_driver *plat_display(void) { return &display_ssd1680; }

void plat_usb_disk_mode(void) {
    ui_show_notice(" USB disk: not yet ");
}
