#include "ui.h"
#include "lcdspi.h"
#include "platform/platform.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "tinyexpr/tinyexpr.h"
#include "calc/calc_vars.h"
#include "script/script_mode.h"
#include "pwm_sound/pwm_sound.h"
#include "keyboard_definition.h"
#include "editor/text_mode.h"
#include "chat_mode.h"
#include "dirent.h"
#if COYOTE_HAS_BT
#include "bt/bt_name.h"
#define BT_NAME_DIR "/coyote"
#endif

#define MENU_W 22
#define MENU_H 6
#define MAX_MENU_ITEMS 16
#define MAX_GRAPH_FN 4
#define MENU_X ((LCD_WIDTH - MENU_W * 8) / 2)
#define MENU_Y ((LCD_HEIGHT - MENU_H * 12) / 2)
#define MODE_MENU_W 24
/* The mode menu's rows: a title, a blank, one row per item, then the box. */
enum { MODE_ROW_TEXT = 0, MODE_ROW_CALCULATOR,
#ifndef COYOTE_NO_AI
       MODE_ROW_CHAT,
#endif
#if COYOTE_HAS_BT
       MODE_ROW_BT_KEYBOARD,
#endif
#ifndef COYOTE_NO_AI
       MODE_ROW_SETTINGS,
#endif
       MODE_ROW_USB_DISK, MODE_ROW_COUNT };
#define MODE_MENU_H (MODE_ROW_COUNT + 3)
#define MODE_MENU_X ((LCD_WIDTH - MODE_MENU_W * 8) / 2)
#define MODE_MENU_Y ((LCD_HEIGHT - MODE_MENU_H * 12) / 2)

typedef struct { char expression[INPUT_BUFFER_SIZE]; int color; bool active; } GraphFn;
typedef struct { char label[32]; } MenuItem;

static GraphFn graph_fns[MAX_GRAPH_FN];
static const int graph_colors[] = {RED, BLUE, GREEN, MAGENTA};

int tab_count = MAX_TABS;
int active_tab = 0;
TabContext tab_contexts[MAX_TABS];
static app_mode_t current_mode = MODE_CALCULATOR;
#if COYOTE_HAS_BT
static app_mode_t previous_mode = MODE_CALCULATOR;
#endif
static ui_idle_hook_t idle_hook;
/* Set by the mode menu, cleared when main.c takes it: the USB disk mode needs
 * the card to itself, which only main.c can arrange. */
static bool usb_disk_request;

void ui_set_idle_hook(ui_idle_hook_t hook) { idle_hook = hook; }
static void ui_idle(void) { if (idle_hook) idle_hook(); }

static void draw_menu_frame(int x, int y, int w, int h, const char* title) {
    draw_rect_spi(x, y, x + w * 8, y + h * 12, BLACK);
    lcd_set_text_color(WHITE, BLACK);
    for (int i = 0; i < w; i++) {
        char c = (i == 0 || i == w-1) ? '+' : '-';
        lcd_print_char_at(WHITE, BLACK, c, 0, x + i*8, y);
        lcd_print_char_at(WHITE, BLACK, c, 0, x + i*8, y + (h-1)*12);
    }
    for (int i = 1; i < h-1; i++) {
        lcd_print_char_at(WHITE, BLACK, '|', 0, x, y + i*12);
        lcd_print_char_at(WHITE, BLACK, '|', 0, x + (w-1)*8, y + i*12);
    }
    int tlen = strlen(title);
    int tx = x + (w*8 - tlen*8) / 2;
    for (int i = 0; i < tlen; i++)
        lcd_print_char_at(WHITE, BLACK, title[i], 0, tx + i*8, y);
}

/* One line of text, at a column and a row of the character grid. */
static void usb_disk_line(int x, int row, const char* text) {
    for (int i = 0; text[i] != '\0'; i++)
        lcd_print_char_at(WHITE, BLACK, text[i], 0, x * 8 + i * 8, row * 12);
}

static void draw_menu_opt(int x, int y, int w, int row, const char* text, bool sel) {
    int len = strlen(text);
    int ox = x + (w*8 - len*8) / 2;
    int fg = sel ? BLACK : WHITE, bg = sel ? WHITE : BLACK;
    for (int i = 0; i < len; i++)
        lcd_print_char_at(fg, bg, text[i], 0, ox + i*8, y + row*12);
}

static void draw_input_field(int x, int y, int w, int row, const char* text, int maxd, bool masked) {
    int fy = y + row*12, fx = x + 8;
    draw_rect_spi(fx, fy, fx + (w-2)*8, fy + 12, BLACK);
    int len = strlen(text);
    int dlen = len > maxd ? maxd : len;
    int dstart = len > maxd ? len - maxd : 0;
    for (int i = 0; i < dlen; i++)
        lcd_print_char_at(BLACK, WHITE, masked ? '*' : text[dstart + i], 0, fx + i*8, fy);
    lcd_print_char_at(BLACK, WHITE, '_', 0, fx + dlen*8, fy);
}

bool ui_show_input_dialog_with(const char* title, const char* initial, char* out, int max_len, unsigned flags) {
    int x = MENU_X, y = (LCD_HEIGHT - 5*12)/2, maxd = MENU_W - 3;
    char input[UI_INPUT_MAX + 1] = {0};
    int len = 0;
    if (initial) {
        /* Start from the given text, which the user may edit or replace. */
        while (initial[len] && len < max_len - 1 && len < UI_INPUT_MAX) { input[len] = initial[len]; len++; }
        input[len] = '\0';
    }
    bool masked = (flags & UI_INPUT_MASKED) != 0, done = false, ok = false;
    draw_menu_frame(x, y, MENU_W, 5, title);
    draw_input_field(x, y, MENU_W, 2, input, maxd, masked);
    while (!done) {
        ui_idle();
        int c = lcd_getc(0);
        if (c == KEY_ENTER && (len > 0 || (flags & UI_INPUT_ALLOW_EMPTY))) {
            strncpy(out, input, max_len-1); out[max_len-1] = '\0';
            done = ok = true;
        } else if (c == KEY_ESC || (c == KEY_BACKSPACE && len == 0)) {
            done = true;
        } else if (c == KEY_BACKSPACE && len > 0) {
            input[--len] = '\0';
            draw_input_field(x, y, MENU_W, 2, input, maxd, masked);
        } else if (c >= 32 && c < 127 && len < max_len-1 && len < UI_INPUT_MAX) {
            if ((flags & UI_INPUT_ANY_CHAR) || (c != '/' && c != '\\' && c != ':' && c != '*' && c != '?' && c != '"' && c != '<' && c != '>' && c != '|')) {
                input[len++] = c; input[len] = '\0';
                draw_input_field(x, y, MENU_W, 2, input, maxd, masked);
            }
        }
        if (!done) plat_sleep_ms(20);
    }
    /* Wiped whether or not it was masked: it may have been a password. */
    memset(input, 0, sizeof(input));
    return ok;
}

bool ui_show_input_dialog(const char* title, char* out, int max_len, unsigned flags) {
    return ui_show_input_dialog_with(title, NULL, out, max_len, flags);
}

static bool run_input_dialog(const char* title, char* out, int max_len) {
    return ui_show_input_dialog(title, out, max_len, 0);
}

static int run_menu(int x, int y, int w, int h, const char* title, MenuItem* items, int cnt, int sel) {
    draw_menu_frame(x, y, w, h, title);
    for (int i = 0; i < cnt; i++) draw_menu_opt(x, y, w, 2+i, items[i].label, i == sel);
    while (1) {
        ui_idle();
        int c = lcd_getc(0);
        if (c == KEY_UP && sel > 0) sel--;
        else if (c == KEY_DOWN && sel < cnt-1) sel++;
        else if (c == KEY_ENTER) return sel;
        else if (c == KEY_ESC || c == KEY_BACKSPACE) return -1;
        else { plat_sleep_ms(20); continue; }
        for (int i = 0; i < cnt; i++) draw_menu_opt(x, y, w, 2+i, items[i].label, i == sel);
        plat_sleep_ms(20);
    }
}

int ui_show_list_menu(const char* title, const char* const* labels, int cnt, int sel) {
    MenuItem items[MAX_MENU_ITEMS];
    if (cnt > MAX_MENU_ITEMS) cnt = MAX_MENU_ITEMS;
    if (cnt <= 0) return -1;
    for (int i = 0; i < cnt; i++) snprintf(items[i].label, sizeof(items[i].label), "%s", labels[i]);
    if (sel < 0 || sel >= cnt) sel = 0;
    int h = cnt + 3;
    return run_menu((LCD_WIDTH - UI_LIST_MENU_W*8)/2, (LCD_HEIGHT - h*12)/2, UI_LIST_MENU_W, h, title, items, cnt, sel);
}

static void draw() {
    lcd_clear();
    draw_rect_spi(0, 295, 320, 320, WHITE);
    for (int i = 0; i < tab_count; i++) {
        int x = i*40 + 10, y = (i == active_tab) ? 295 : 300;
        draw_rect_spi(x, y, x+20, 320, GRAY);
        lcd_print_char_at(WHITE, GRAY, '1'+i, 0, x+5, y+5);
    }
    set_current_y(12); set_current_x(0);
}

app_mode_t ui_get_current_mode() { return current_mode; }

void ui_set_current_mode(app_mode_t mode) {
    current_mode = mode;
    if (mode == MODE_CALCULATOR) { draw(); ui_redraw_tab_content(); }
    else if (mode == MODE_CHAT) chat_mode_redraw();
    else text_mode_redraw();
}

void update_active_tab(int t) {
    if (t >= 0 && t < tab_count) {
        if (active_tab != t) sound_play(SND_TAB_SWITCH);
        active_tab = t; draw(); ui_redraw_tab_content();
    }
}

void ui_init() {
    memset(tab_contexts, 0, sizeof(tab_contexts));
    lcd_init(); draw(); ui_redraw_tab_content();
}

TabContext* ui_get_tab_context(int i) { return (i >= 0 && i < MAX_TABS) ? &tab_contexts[i] : NULL; }
int ui_get_active_tab_idx() { return active_tab; }

void ui_add_to_history(int idx, const char* expr, double result) {
    if (idx < 0 || idx >= MAX_TABS) return;
    TabContext* ctx = &tab_contexts[idx];
    if (ctx->history_count >= MAX_HISTORY) {
        memmove(&ctx->history[0], &ctx->history[1], sizeof(HistoryItem)*(MAX_HISTORY-1));
        ctx->history_count = MAX_HISTORY - 1;
    }
    strncpy(ctx->history[ctx->history_count].expression, expr, INPUT_BUFFER_SIZE-1);
    ctx->history[ctx->history_count].result = result;
    ctx->history[ctx->history_count].has_result = true;
    ctx->history_count++;
}

static void draw_graph_fn(const char* expr, int color) {
    if (!expr || !expr[0]) return;
    double x_val;
    te_expr *e = calc_compile(expr, "x", &x_val);
    if (!e) return;
    int last_sy = -1;
    for (int sx = 0; sx < 320; sx++) {
        x_val = (sx - 160) / 16.0;
        double yv = te_eval(e);
        if (isnan(yv) || isinf(yv)) { last_sy = -1; continue; }
        int sy = 154 - (int)(yv * 16);
        if (sy >= 14 && sy <= 294) {
            if (last_sy != -1) {
                int ys = last_sy < sy ? last_sy : sy, ye = last_sy < sy ? sy : last_sy;
                for (int y = ys; y <= ye; y++) if (y >= 14 && y <= 294) spi_draw_pixel(sx, y, color);
            } else spi_draw_pixel(sx, sy, color);
            last_sy = sy;
        } else last_sy = -1;
    }
    te_free(e);
}

void ui_draw_graph(const char* expr) {
    if (!expr || !expr[0]) return;
    double x_val;
    te_expr *e = calc_compile(expr, "x", &x_val);
    if (!e) {
        set_current_x(0); set_current_y(20);
        lcd_print_string("Graph Error");
        return;
    }
    te_free(e);
    draw_rect_spi(0, 154, 319, 154, GRAY);
    draw_rect_spi(160, 14, 160, 294, GRAY);
    for (int i = 0; i < MAX_GRAPH_FN; i++)
        if (graph_fns[i].active) draw_graph_fn(graph_fns[i].expression, graph_fns[i].color);
    draw_graph_fn(expr, RED);
}

bool ui_graph_add_function(const char* expr) {
    for (int i = 0; i < MAX_GRAPH_FN; i++) {
        if (!graph_fns[i].active) {
            strncpy(graph_fns[i].expression, expr, INPUT_BUFFER_SIZE-1);
            graph_fns[i].color = graph_colors[i];
            graph_fns[i].active = true;
            return true;
        }
    }
    return false;
}

void ui_graph_clear_all() {
    for (int i = 0; i < MAX_GRAPH_FN; i++) { graph_fns[i].active = false; graph_fns[i].expression[0] = '\0'; }
}

void ui_redraw_input_only() {
    TabContext* ctx = &tab_contexts[active_tab];
    if (active_tab == 3) {
        draw_rect_spi(0, 280, 320, 294, WHITE);
        set_current_x(0); set_current_y(281);
        lcd_set_text_color(BLACK, WHITE);
        lcd_print_string("f(x)="); lcd_print_string(ctx->current_input);
    } else {
        int y = ctx->history_count * 24;
        draw_rect_spi(0, y, 320, y+8, WHITE);
        set_current_x(0); set_current_y(y);
        lcd_set_text_color(BLACK, WHITE);
        lcd_print_string("> "); lcd_print_string(ctx->current_input);
    }
}

void ui_redraw_tab_content() {
    TabContext* ctx = &tab_contexts[active_tab];
    if (active_tab == 3) {
        draw_rect_spi(0, 0, 320, 294, BLACK);
        if (ctx->history_count > 0) ui_draw_graph(ctx->history[ctx->history_count-1].expression);
        ui_redraw_input_only();
    } else {
        draw_rect_spi(0, 0, 320, 294, WHITE);
        set_current_x(0); set_current_y(0);
        lcd_set_text_color(BLACK, WHITE);
        for (int i = 0; i < ctx->history_count; i++) {
            char buf[64];
            lcd_print_string(ctx->history[i].expression);
            snprintf(buf, sizeof(buf), "\n = %.10g\n", ctx->history[i].result);
            lcd_print_string(buf);
        }
        lcd_print_string("> "); lcd_print_string(ctx->current_input);
    }
}

static void redraw_current_mode(void) {
    if (current_mode == MODE_CALCULATOR) ui_redraw_tab_content();
#ifndef COYOTE_NO_AI
    else if (current_mode == MODE_CHAT) chat_mode_redraw();
#endif
    else text_mode_redraw();
}

void ui_show_mode_menu() {
    MenuItem items[MODE_ROW_COUNT] = {
        [MODE_ROW_TEXT] = {" Text "},
        [MODE_ROW_CALCULATOR] = {" Calculator "},
#ifndef COYOTE_NO_AI
        [MODE_ROW_CHAT] = {" Chat "},
#endif
#if COYOTE_HAS_BT
        [MODE_ROW_BT_KEYBOARD] = {" Bluetooth "},
#endif
#ifndef COYOTE_NO_AI
        [MODE_ROW_SETTINGS] = {" Connection settings "},
#endif
        [MODE_ROW_USB_DISK] = {" USB disk "},
    };
    int start = current_mode == MODE_TEXT ? MODE_ROW_TEXT
#ifndef COYOTE_NO_AI
              : current_mode == MODE_CHAT ? MODE_ROW_CHAT
#endif
              : MODE_ROW_CALCULATOR;
    int sel = run_menu(MODE_MENU_X, MODE_MENU_Y, MODE_MENU_W, MODE_MENU_H, " MODE ", items,
                       MODE_ROW_COUNT, start);
    if (sel == MODE_ROW_TEXT) ui_set_current_mode(MODE_TEXT);
    else if (sel == MODE_ROW_CALCULATOR) ui_set_current_mode(MODE_CALCULATOR);
#ifndef COYOTE_NO_AI
    else if (sel == MODE_ROW_CHAT) ui_set_current_mode(MODE_CHAT);
#endif
#if COYOTE_HAS_BT
    else if (sel == MODE_ROW_BT_KEYBOARD) { previous_mode = current_mode; current_mode = MODE_BT_KEYBOARD; }
#endif
#ifndef COYOTE_NO_AI
    /* The settings draw over the whole screen; repaint the mode they covered. */
    else if (sel == MODE_ROW_SETTINGS) { chat_mode_show_connection_settings(); ui_set_current_mode(current_mode); }
#endif
    /* Handing the card to a computer takes the screen; main.c runs it. */
    else if (sel == MODE_ROW_USB_DISK) { usb_disk_request = true; redraw_current_mode(); }
    else redraw_current_mode();
}

#if COYOTE_HAS_BT
void ui_bt_keyboard_show(const char *text) {
    lcd_clear();
    set_current_x(0);
    set_current_y(12);
    lcd_print_string((char *)text);
}

void ui_bt_keyboard_done(void) {
    ui_set_current_mode(previous_mode);
}
#endif

bool ui_take_usb_disk_request() {
    bool requested = usb_disk_request;
    usb_disk_request = false;
    return requested;
}

/* The card belongs to the computer while this is up, so the screen says what
 * to do about it rather than pretending the rest of the device is usable. */
void ui_usb_disk_show(bool host_attached, uint32_t blocks) {
    static bool drawn = false, shown_attached = false;
    static uint32_t shown_blocks = 0u;
    char text[32];

    if (drawn && shown_attached == host_attached && shown_blocks == blocks) return;
    drawn = true;
    shown_attached = host_attached;
    shown_blocks = blocks;

    draw_menu_frame(1, 1, 38, 12, " USB DISK ");
    usb_disk_line(1, 2, " The card is the computer's now.");
    usb_disk_line(1, 3, " It shows up there as a disk.");
    usb_disk_line(1, 5, " Eject it on the computer first,");
    usb_disk_line(1, 6, " then press Esc to hand it back.");

    if (blocks == 0u) snprintf(text, sizeof(text), " Card:  none");
    else if (blocks / 2048u >= 1024u)
        snprintf(text, sizeof(text), " Card:  %lu.%lu GB", (unsigned long)(blocks / 2048u / 1024u),
                 (unsigned long)((blocks / 2048u % 1024u) / 102u));
    else snprintf(text, sizeof(text), " Card:  %lu MB", (unsigned long)(blocks / 2048u));
    usb_disk_line(1, 8, text);

    usb_disk_line(1, 9, host_attached ? " USB:   connected" : " USB:   waiting for a computer");

    usb_disk_line(1, 10, " Use the Pico's own USB port.");
}

void ui_usb_disk_done() {
    redraw_current_mode();
}

void ui_show_notice(const char* text) {
    draw_menu_frame(MENU_X, MENU_Y, MENU_W, 3, "");
    draw_menu_opt(MENU_X, MENU_Y, MENU_W, 1, text, false);
    for (int i = 0; i < 40; i++) { ui_idle(); plat_sleep_ms(20); }
    redraw_current_mode();
}

static void help_row(int row, const char *text, bool bar) {
    int width = LCD_WIDTH / 8;
    for (int i = 0; i < width; i++) {
        char ch = text && text[i] ? text[i] : ' ';
        if (!ch) ch = ' ';
        lcd_print_char_at(bar ? WHITE : BLACK, bar ? BLACK : WHITE, ch, 0, i * 8, row * 12);
        if (text && !text[i]) text = NULL;
    }
}

void ui_show_help_page(const char* title, const char* const* lines, int count) {
    int area = LCD_HEIGHT / 12 - 2, top = 0, drawn = -1;
    while (1) {
        if (top != drawn) {
            lcd_clear();
            help_row(0, title, true);
            for (int r = 0; r < area; r++) help_row(1 + r, top + r < count ? lines[top + r] : "", false);
            help_row(area + 1, count > area ? " Up/Down: scroll   Esc: close" : " Esc: close", true);
            drawn = top;
        }
        ui_idle();
        int c = lcd_getc(0);
        if (c == KEY_UP && top > 0) top--;
        else if (c == KEY_DOWN && top + area < count) top++;
        else if (c == KEY_ESC || c == KEY_ENTER || c == KEY_BACKSPACE) return;
        else plat_sleep_ms(20);
    }
}

/* The settings that belong to the device, not to a mode: opened with F10 from
 * any mode.  Whatever it draws over is repainted when it closes. */
void ui_show_global_menu(void) {
    enum { ROW_WIFI, ROW_SCRIPT, ROW_REPL, ROW_BEEPS, ROW_BT_NAME, ROW_BOOTLOADER };
    const char *labels[6];
    int rows[6], count, sel = 0;
    char beeps[24], btname[UI_LIST_MENU_W];

    while (1) {
        count = 0;
        snprintf(beeps, sizeof(beeps), " %s beeps ", sound_is_enabled() ? "Disable" : "Enable");
#ifndef COYOTE_NO_AI
        labels[count] = " Wi-Fi settings "; rows[count++] = ROW_WIFI;
#endif
        labels[count] = " Run script "; rows[count++] = ROW_SCRIPT;
        labels[count] = " Lua console "; rows[count++] = ROW_REPL;
        labels[count] = beeps; rows[count++] = ROW_BEEPS;
#if COYOTE_HAS_BT
        snprintf(btname, sizeof(btname), " Bluetooth name: %s ", bt_name_get());
        labels[count] = btname; rows[count++] = ROW_BT_NAME;
#else
        (void)btname;
#endif
        labels[count] = " Reboot to bootloader "; rows[count++] = ROW_BOOTLOADER;
        redraw_current_mode();
        sel = ui_show_list_menu(" SETTINGS ", labels, count, sel);
        if (sel < 0) break;
        if (rows[sel] == ROW_BEEPS) sound_set_enabled(!sound_is_enabled());
        else if (rows[sel] == ROW_SCRIPT) script_mode_run_menu();
        else if (rows[sel] == ROW_REPL) script_mode_repl();
#ifndef COYOTE_NO_AI
        else if (rows[sel] == ROW_WIFI) chat_mode_show_wifi_settings();
#endif
#if COYOTE_HAS_BT
        else if (rows[sel] == ROW_BT_NAME) {
            char entered[BT_NAME_MAX + 1];
            strcpy(entered, bt_name_get());
            redraw_current_mode();
            if (ui_show_input_dialog(" BLUETOOTH NAME ", entered, sizeof(entered), UI_INPUT_ANY_CHAR) &&
                bt_name_set(entered) && !bt_name_save(BT_NAME_DIR)) {
                ui_show_notice("Name not saved");
            }
        }
#endif
        else if (rows[sel] == ROW_BOOTLOADER) {
            lcd_clear(); lcd_print_string("Rebooting...\n"); plat_sleep_ms(500); plat_reboot_to_bootloader();
        }
    }
    redraw_current_mode();
}

static bool has_suffix(const char *name, const char *suffix) {
    size_t n = strlen(name), m = suffix ? strlen(suffix) : 0;
    return m == 0 || (n >= m && strcmp(name + n - m, suffix) == 0);
}

void ui_poll_background(void) { ui_idle(); }

bool ui_show_file_menu_matching(const char* dir, const char* suffix, const char* title, char* out, int max_len) {
    MenuItem items[MAX_MENU_ITEMS];
    char fnames[MAX_MENU_ITEMS][32];
    int cnt = 0;
    bool has = false;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && cnt < MAX_MENU_ITEMS) {
            if (e->d_name[0] == '.' && (e->d_name[1] == '\0' || (e->d_name[1] == '.' && e->d_name[2] == '\0'))) continue;
            if (!has_suffix(e->d_name, suffix)) continue;
            strncpy(fnames[cnt], e->d_name, 31); fnames[cnt][31] = '\0';
            snprintf(items[cnt].label, 32, " %.28s ", e->d_name);
            cnt++; has = true;
        }
        closedir(d);
    }
    if (!cnt) { strcpy(items[0].label, " (empty) "); cnt = 1; }
    int h = cnt + 3; if (h > 20) h = 20;
    int sel = run_menu(MENU_X, (LCD_HEIGHT - h*12)/2, MENU_W, h, title, items, cnt, 0);
    if (sel >= 0 && has && out) { strncpy(out, fnames[sel], max_len-1); out[max_len-1] = '\0'; return true; }
    return false;
}

bool ui_show_file_menu(const char* dir, char* out, int max_len) {
    return ui_show_file_menu_matching(dir, NULL, " FILES ", out, max_len);
}

bool ui_show_save_prompt(char* out, int max_len) { return run_input_dialog(" SAVE AS ", out, max_len); }

bool ui_show_save_prompt_with(const char* initial, char* out, int max_len) {
    return ui_show_input_dialog_with(" SAVE AS ", initial, out, max_len, 0);
}

void ui_show_graph_menu() {
    MenuItem items[] = {{" Add Function "}, {" Clear All "}, {" Cancel "}};
    int sel = run_menu(MENU_X, MENU_Y, MENU_W, MENU_H, " GRAPH ", items, 3, 0);
    TabContext* ctx = ui_get_tab_context(3);
    if (sel == 0 && ctx->history_count > 0) ui_graph_add_function(ctx->history[ctx->history_count-1].expression);
    else if (sel == 1) ui_graph_clear_all();
    ui_redraw_tab_content();
}
