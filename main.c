#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "platform/platform.h"
#include "keyboard_definition.h"
#include "lcdspi.h"
#include "tinyexpr/tinyexpr.h"
#include "calc/calc_vars.h"
#include "UI/ui.h"
#include "pwm_sound/pwm_sound.h"
#include "config.h"
#include "editor/text_mode.h"
#include "UI/chat_mode.h"
#include "dirent.h"
#include "services/app_services.h"
#include "time/time_service.h"
#include "storage/screenshot.h"
#if COYOTE_HAS_BT
#include "bt/bt_hid.h"
#include "bt/bt_name.h"
#endif

#define COYOTE_DIR "/coyote"
#define KEY_SCREENSHOT 0x13 /* Ctrl+S */

static void read_lcd_row(int y, unsigned char *pixels, void *context) {
    (void)context;
    read_buffer_spi(0, y, LCD_WIDTH - 1, y, pixels);
}

static void take_screenshot(void) {
    char name[SCREENSHOT_NAME_CAPACITY], text[24];
    bool saved = screenshot_save(COYOTE_DIR, LCD_WIDTH, LCD_HEIGHT, read_lcd_row, NULL, name) == 0;
    if (saved) snprintf(text, sizeof(text), "Saved %s", name);
    else snprintf(text, sizeof(text), "Screenshot failed");
    sound_play(saved ? SND_BEEP : SND_ERROR);
    ui_show_notice(text);
}

void handle_keyboard() {
    int c = lcd_getc(0);
#if COYOTE_HAS_BT
    static bool bt_mode_active;
    if (ui_get_current_mode() == MODE_BT_KEYBOARD) {
        if (!bt_mode_active) {
            bt_hid_init();
            bt_mode_active = true;
        }
        bt_hid_poll();
        if (c == KEY_ESC) {
            bt_hid_leave();
            bt_mode_active = false;
            ui_bt_keyboard_done();
        } else if (c != KEY_NONE && c != -1) {
            bt_hid_key(c, plat_keyboard_raw_key());
        }
        return;
    }
#endif
    if (c == KEY_SCREENSHOT) { take_screenshot(); return; }
    if (c == KEY_HOME) { ui_show_mode_menu(); return; }
    if (c == KEY_F10) { ui_show_global_menu(); return; }
    if (ui_get_current_mode() == MODE_TEXT) { text_mode_handle_input(c); return; }
    if (ui_get_current_mode() == MODE_CHAT) { chat_mode_handle_input(c); return; }

    int idx = ui_get_active_tab_idx();
    TabContext* ctx = ui_get_tab_context(idx);

    if (c >= KEY_F1 && c <= KEY_F4) { update_active_tab(c - KEY_F1); return; }

    switch (c) {
        case KEY_F6: if (idx == 3) ui_show_graph_menu(); break;
        case KEY_ENTER: {
            double a = (idx == 3) ? 0 : calc_eval(ctx->current_input);
            sound_play((idx == 3 || !isnan(a)) ? SND_BEEP : SND_ERROR);
            ui_add_to_history(idx, ctx->current_input, a);
            memset(ctx->current_input, 0, sizeof(ctx->current_input));
            ctx->input_index = 0;
            ui_redraw_tab_content();
            break;
        }
        case KEY_BACKSPACE:
            if (ctx->input_index > 0) {
                ctx->current_input[--ctx->input_index] = '\0';
                ui_redraw_input_only();
            }
            break;
        default:
            if (c > 0 && c < 128 && ctx->input_index < INPUT_BUFFER_SIZE - 1) {
                ctx->current_input[ctx->input_index++] = c;
                ctx->current_input[ctx->input_index] = '\0';
                ui_redraw_input_only();
            }
    }
}

/* Background work: runs on every main loop iteration and while a menu waits. */
static void services_poll(void) { app_services_poll(); time_service_poll(); }

void coyote_main(void) {
    plat_init();
    plat_keyboard_init();
    sound_init();
    ui_init();

    if (plat_fs_init()) {
        DIR *dir = opendir(COYOTE_DIR);
        if (!dir) mkdir(COYOTE_DIR, 0755);
        else closedir(dir);
    }

    app_services_init();
    time_service_init(COYOTE_DIR);
    ui_set_idle_hook(services_poll);
    chat_mode_init();
#if COYOTE_HAS_BT
    bt_name_load(COYOTE_DIR);
#endif

    while (1) {
        handle_keyboard();
        /* The mode menu asks for the card; it is handed over here, where the
         * filesystem and the main loop are. */
        if (ui_take_usb_disk_request()) plat_usb_disk_mode();
        services_poll();
        plat_sleep_ms(20);
    }
}
