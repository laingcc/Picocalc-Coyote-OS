#include "script/script_mode.h"

#include <stdio.h>
#include <string.h>

#include "UI/ui.h"
#include "keyboard_definition.h"
#include "lcdspi.h"
#include "platform/platform.h"
#include "pwm_sound/pwm_sound.h"
#include "script/script.h"
#include "storage/file_store.h"

#define SCRIPT_DIR "/coyote"
#define ABORT_POLL_MS 100u

static uint32_t last_poll;

static void host_print(void *ctx, const char *text) {
    char chunk[64];
    size_t n = 0u;

    (void)ctx;
    for (; *text; text++) {
        char c = *text;
        if (c != '\n' && (c < 32 || c > 126)) c = '?';
        chunk[n++] = c;
        if (n == sizeof(chunk) - 1u) { chunk[n] = '\0'; lcd_print_string(chunk); n = 0u; }
    }
    chunk[n] = '\0';
    if (n > 0u) lcd_print_string(chunk);
}

/* Reading the keyboard takes a few milliseconds, so look only now and then. */
static bool host_aborted(void *ctx) {
    uint32_t now = plat_millis();

    (void)ctx;
    if (now - last_poll < ABORT_POLL_MS) return false;
    last_poll = now;
    ui_poll_background();
    return lcd_getc(0) == KEY_ESC;
}

static void host_sleep(void *ctx, unsigned ms) {
    (void)ctx;
    while (ms > 0u) {
        unsigned step = ms > 20u ? 20u : ms;
        plat_sleep_ms(step);
        ui_poll_background();
        ms -= step;
    }
}

static unsigned host_millis(void *ctx) { (void)ctx; return plat_millis(); }
static void host_sound(void *ctx, int kind) { (void)ctx; sound_play(kind == 0 ? SND_BEEP : SND_ERROR); }

static bool host_ask(void *ctx, const char *prompt, char *out, size_t capacity) {
    char title[24];

    (void)ctx;
    snprintf(title, sizeof(title), " %.20s ", prompt[0] ? prompt : "Input");
    out[0] = '\0';
    return ui_show_input_dialog(title, out, (int)capacity, UI_INPUT_ANY_CHAR | UI_INPUT_ALLOW_EMPTY);
}

static void wait_for_key(void) {
    host_print(NULL, "\n[press a key]");
    while (1) {
        int c = lcd_getc(0);
        if (c != KEY_NONE && c != -1) return;
        ui_poll_background();
        plat_sleep_ms(20);
    }
}

void script_mode_run_source(const char *source, size_t length, const char *name) {
    static const script_host_t host = {NULL, SCRIPT_DIR, host_print, host_aborted, host_sleep,
                                       host_millis, host_sound, host_ask};
    char message[160];
    script_status_t status;

    lcd_clear();
    set_current_x(0);
    set_current_y(0);
    lcd_set_text_color(BLACK, WHITE);
    host_print(NULL, "[Esc stops]\n");
    last_poll = plat_millis();
    status = script_run(&host, source, length, name, message, sizeof(message));
    if (status != SCRIPT_OK) {
        sound_play(SND_ERROR);
        host_print(NULL, "\n");
        host_print(NULL, status == SCRIPT_ABORTED ? "[stopped]" : message);
    }
    wait_for_key();
}

void script_mode_run_menu(void) {
    static char source[SCRIPT_FILE_MAX + 1u];
    char name[32], path[FILE_STORE_PATH_CAPACITY];
    FILE *file;
    size_t length;

    if (!ui_show_file_menu_matching(SCRIPT_DIR, ".lua", " RUN SCRIPT ", name, sizeof(name))) return;
    file = file_store_path(path, SCRIPT_DIR, name) == 0 ? file_store_open(path) : NULL;
    if (file == NULL) { ui_show_notice("Cannot open"); return; }
    length = fread(source, 1, SCRIPT_FILE_MAX, file);
    fclose(file);
    script_mode_run_source(source, length, name);
}
