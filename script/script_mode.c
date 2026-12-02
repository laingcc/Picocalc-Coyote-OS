#include "script/script_mode.h"

#include <stdio.h>
#include <string.h>

#include "UI/ui.h"
#include "keyboard_definition.h"
#include "lcdspi.h"
#include "platform/platform.h"
#include "pwm_sound/pwm_sound.h"
#include "script/console.h"
#include "script/script.h"
#include "script/script_capture.h"
#include "storage/file_store.h"

#define SCRIPT_DIR "/coyote"
#define ABORT_POLL_MS 100u
#define PAINT_MS 150u
#define BLINK_MS 500u
#define CELL_W 8
#define CELL_H 12
#define MAX_ROWS (GFX_MAX_HEIGHT / CELL_H)
#define REPL_LINE_MAX 1024

static uint32_t last_poll;

/* ---- The console on screen ------------------------------------------------
 * What a script prints, and what is typed to it, go through one console that
 * is painted cell by cell, only where it changed. */

static console_t console;
static uint16_t shown[MAX_ROWS][CONSOLE_COLS_MAX];
static uint32_t last_paint;

static int screen_rows(void) { int r = LCD_HEIGHT / CELL_H; return r > MAX_ROWS ? MAX_ROWS : r; }
static int screen_cols(void) { int c = LCD_WIDTH / CELL_W; return c > CONSOLE_COLS_MAX ? CONSOLE_COLS_MAX : c; }

static void console_open(void) {
    lcd_clear();
    memset(shown, 0xFF, sizeof(shown));
    console_init(&console, screen_cols());
    last_paint = 0u;
}

static void console_paint(bool cursor_on) {
    static char chars[MAX_ROWS][CONSOLE_COLS_MAX];
    int cursor[2], rows = screen_rows(), cols = screen_cols();

    console_compose(&console, rows, chars, cursor);
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            bool at_cursor = cursor_on && r == cursor[0] && c == cursor[1];
            uint16_t cell = (uint16_t)(((at_cursor ? 1u : 0u) << 8) | (unsigned char)chars[r][c]);
            if (cell == shown[r][c]) continue;
            lcd_print_char_at(at_cursor ? WHITE : BLACK, at_cursor ? BLACK : WHITE, chars[r][c], 0,
                              c * CELL_W, r * CELL_H);
            shown[r][c] = cell;
        }
    }
    last_paint = plat_millis();
}

static void host_print(void *ctx, const char *text) {
    (void)ctx;
    console_print(&console, text);
    /* Painting every line of a long print would crawl; the end of the script
     * paints what is left. */
    if (plat_millis() - last_paint >= PAINT_MS) console_paint(false);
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

/* Read a line at the bottom of the console.  False when Esc was pressed on an
 * empty line. */
static bool read_line(const char *prompt, char *out, size_t capacity) {
    uint32_t started = plat_millis();

    console_begin_input(&console, prompt);
    console_paint(true);
    while (1) {
        int c = lcd_getc(0);
        bool blink = ((plat_millis() - started) / BLINK_MS) % 2u == 0u;

        if (c == KEY_NONE || c == -1) {
            ui_poll_background();
            plat_sleep_ms(20);
            console_paint(blink);
            continue;
        }
        switch (console_key(&console, c)) {
            case CONSOLE_KEY_SUBMIT:
                snprintf(out, capacity, "%s", console_input(&console));
                console_paint(false);
                return true;
            case CONSOLE_KEY_CANCEL:
                console_paint(false);
                console.inputting = false;
                return false;
            default:
                started = plat_millis();   /* a key press shows the cursor again */
                console_paint(true);
        }
    }
}

static bool host_ask(void *ctx, const char *prompt, char *out, size_t capacity) {
    (void)ctx;
    console_print(&console, prompt);
    return read_line("? ", out, capacity);
}

static const script_host_t host = {NULL, SCRIPT_DIR, host_print, host_aborted, host_sleep,
                                   host_millis, host_sound, host_ask};

static void wait_for_key(void) {
    console_print(&console, "\n[press a key]");
    console_paint(false);
    while (1) {
        int c = lcd_getc(0);
        if (c != KEY_NONE && c != -1) return;
        ui_poll_background();
        plat_sleep_ms(20);
    }
}

/* The agent's script asks the person at the device in a box over the chat
 * screen, which the caller redraws afterwards. */
static bool agent_ask(void *ctx, const char *prompt, char *out, size_t capacity) {
    char title[24];

    (void)ctx;
    snprintf(title, sizeof(title), " %.20s ", prompt[0] ? prompt : "Input");
    out[0] = '\0';
    return ui_show_input_dialog(title, out, (int)capacity, UI_INPUT_ANY_CHAR | UI_INPUT_ALLOW_EMPTY);
}

script_status_t script_mode_run_agent(const char *source, size_t length, unsigned time_limit_ms,
                                      char *output, size_t output_capacity, size_t *output_length,
                                      char *message, size_t message_capacity, bool *stopped_by_user) {
    static const script_host_t base = {NULL, SCRIPT_DIR, NULL, host_aborted, host_sleep,
                                       host_millis, host_sound, agent_ask};

    last_poll = plat_millis();
    return script_capture(&base, time_limit_ms, source, length, "agent", output, output_capacity,
                          output_length, message, message_capacity, stopped_by_user);
}

void script_mode_run_source(const char *source, size_t length, const char *name) {
    char message[160];
    script_status_t status;

    console_open();
    console_print(&console, "[Esc stops]\n");
    last_poll = plat_millis();
    status = script_run(&host, source, length, name, message, sizeof(message));
    if (status != SCRIPT_OK) {
        sound_play(SND_ERROR);
        console_print(&console, "\n");
        console_print(&console, status == SCRIPT_ABORTED ? "[stopped]" : message);
    }
    wait_for_key();
}

/* The Lua console: lines typed are evaluated at once, in a session that keeps
 * what they define.  A line that is not yet a whole statement asks for more. */
void script_mode_repl(void) {
    static char pending[REPL_LINE_MAX + 1u];
    char line[CONSOLE_INPUT_MAX + 1u], message[160];
    script_session_t *session;
    size_t length = 0u;

    console_open();
    last_poll = plat_millis();
    session = script_session_open(&host, message, sizeof(message));
    if (session == NULL) {
        console_print(&console, message[0] ? message : "cannot start Lua");
        wait_for_key();
        return;
    }
    console_print(&console, "Lua 5.4  Esc on an empty line exits\n");
    while (1) {
        bool incomplete = false;
        script_status_t status;

        if (!read_line(length == 0u ? "> " : ">> ", line, sizeof(line))) break;
        if (length + strlen(line) + 2u > sizeof(pending)) {
            console_print(&console, "line too long\n");
            length = 0u;
            continue;
        }
        if (length > 0u) pending[length++] = '\n';
        memcpy(pending + length, line, strlen(line) + 1u);
        length += strlen(line);

        last_poll = plat_millis();
        status = script_session_eval(session, pending, length, message, sizeof(message), &incomplete);
        if (status == SCRIPT_OK) {
            length = 0u;
        } else if (incomplete) {
            continue;                    /* wait for the rest */
        } else {
            sound_play(SND_ERROR);
            console_print(&console, status == SCRIPT_ABORTED ? "[stopped]" : message);
            console_print(&console, "\n");
            length = 0u;
        }
    }
    script_session_close(session);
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
