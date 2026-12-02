/*
 * The ZQ-4400's 57-key diode matrix, scanned on a FreeRTOS task.
 *
 * Every 5 ms each row is driven low in turn and the columns read; a key that
 * holds a new state for DEBOUNCE_MS counts.  Key-downs go through the layout
 * below and into a queue as Coyote key codes (keyboard_definition.h), the same
 * codes the PicoCalc's keyboard sends.  Shift, 2nd, SMBL and Ctrl are real
 * held modifiers: the matrix sees chords, so they apply while held.  CAPS
 * latches.
 *
 * The layout follows the legends on the Sharp ZQ-4400/4450 keymat.  The
 * keyboard has no number row (the organiser's digits were on the lid's
 * keypad), so:
 *
 *   2nd  + Q..P = 1..0, + A..L = + - * / ^ ( ) = %  (the calculator layer)
 *   SMBL + Q..P = ! @ # $ % ^ & * ( ), + A..L = ` ~ | \ [ ] { } _,
 *          + Z..N = ' " < > ? ;
 *   Shift + , = ;   Shift + . = :   (as printed above those keys)
 *
 * The organiser's app keys carry Coyote's function keys: CALENDAR, SCHEDULE,
 * ANN, TO DO, TEL, MEMO = F1-F6; HOME = Home (the mode menu); ON = Esc;
 * EXPENSE = Tab; WORLD = Ctrl.  OFF and CALC/CONV are free.
 */

#include <string.h>

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "board.h"
#include "keyboard_definition.h"

#define SCAN_MS      5
#define DEBOUNCE_MS  15
#define REPEAT_DELAY_MS 450     /* arrows and backspace repeat while held */
#define REPEAT_MS    60

/* What a key is, beyond the character it types. */
enum { K_NONE = 0, K_SHIFT = 0x100, K_FN, K_SYM, K_CTRL, K_CAPS };

/* One switch (SW number from keymap.csv): plain, with Shift, with 2nd, with
 * SMBL.  0 in a modifier column means "same as plain". */
typedef struct { int plain, shift, fn, sym; } key_def_t;

static const key_def_t LAYOUT[58] = {
    /* row 1: ON, CALENDAR, SCHEDULE, ANN, TO DO, TEL, the arrow cluster, SEARCH */
    [1]  = {KEY_ESC},                                       /* ON */
    [2]  = {KEY_F1}, [3] = {KEY_F2}, [4] = {KEY_F3}, [5] = {KEY_F4}, [6] = {KEY_F5},
    [7]  = {KEY_LEFT}, [8] = {KEY_UP}, [9] = {KEY_RIGHT},   /* ◁, MARK ▲, ▷ */
    [10] = {KEY_UP}, [11] = {KEY_DOWN},                     /* SEARCH ▲ ▼ */
    /* row 2: OFF, MEMO, EXPENSE, WORLD, HOME, CALC/CONV, SECRET ▼ */
    [12] = {K_NONE},                                        /* OFF: kept for sleep */
    [13] = {KEY_F6}, [14] = {KEY_TAB}, [15] = {K_CTRL}, [16] = {KEY_HOME},
    [17] = {KEY_F10},                                       /* CALC/CONV: the global settings */
    [18] = {KEY_DOWN},
    /* Q..P: 2nd = digits, SMBL = the symbols above them on a PC keyboard */
    [19] = {'q', 0, '1', '!'}, [20] = {'w', 0, '2', '@'}, [21] = {'e', 0, '3', '#'},
    [22] = {'r', 0, '4', '$'}, [23] = {'t', 0, '5', '%'}, [24] = {'y', 0, '6', '^'},
    [25] = {'u', 0, '7', '&'}, [26] = {'i', 0, '8', '*'}, [27] = {'o', 0, '9', '('},
    [28] = {'p', 0, '0', ')'},
    [29] = {KEY_BACKSPACE, 0, KEY_DEL},                     /* BS */
    /* A..L: 2nd = the calculator's operators */
    [30] = {'a', 0, '+', '`'}, [31] = {'s', 0, '-', '~'}, [32] = {'d', 0, '*', '|'},
    [33] = {'f', 0, '/', '\\'}, [34] = {'g', 0, '^', '['}, [35] = {'h', 0, '(', ']'},
    [36] = {'j', 0, ')', '{'}, [37] = {'k', 0, '=', '}'}, [38] = {'l', 0, '%', '_'},
    [39] = {KEY_ENTER},                                     /* ↵ */
    /* ⇧, Z..M, comma, full stop, ⇧ */
    [40] = {K_SHIFT},
    [41] = {'z', 0, 0, '\''}, [42] = {'x', 0, 0, '"'}, [43] = {'c', 0, 0, '<'},
    [44] = {'v', 0, 0, '>'}, [45] = {'b', 0, 0, '?'}, [46] = {'n', 0, 0, ';'},
    [47] = {'m', 0, 0, ':'},
    [48] = {',', ';', 0, ';'}, [49] = {'.', ':', 0, ':'},
    [50] = {K_SHIFT},
    /* 2nd, CAPS, SMBL, SPACE, INS, DEL, ENTER */
    [51] = {K_FN}, [52] = {K_CAPS}, [53] = {K_SYM},
    [54] = {' ', 0, KEY_TAB}, [55] = {KEY_INSERT}, [56] = {KEY_DEL}, [57] = {KEY_ENTER},
};

/* (row, col) -> SW number, from keymap.csv. */
static const uint8_t SWITCH[ZQ_ROWS][ZQ_COLS] = {
    { 1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11},
    {12, 13, 14, 15, 16, 17, 18,  0,  0,  0,  0},
    {19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29},
    {30, 31, 32, 33, 34, 35, 36, 37, 38, 39,  0},
    {40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50},
    {51, 52, 53, 54, 55, 56, 57,  0,  0,  0,  0},
};

static const int col_gpio[ZQ_COLS] = ZQ_COL_GPIOS;
static const int row_gpio[ZQ_ROWS] = ZQ_ROW_GPIOS;
static QueueHandle_t keys;
static volatile int raw_key = -1;
static bool caps;               /* CAPS latched */

static bool repeats(int code) {
    return code == KEY_BACKSPACE || code == KEY_DEL || code == KEY_LEFT ||
           code == KEY_RIGHT || code == KEY_UP || code == KEY_DOWN;
}

/* The code a key types with the modifiers held now; K_NONE for none. */
static int translate(int sw, bool shift, bool fn, bool sym, bool ctrl) {
    const key_def_t *k = &LAYOUT[sw];
    int c = k->plain;
    if (c >= K_SHIFT) return K_NONE;
    bool letter = c >= 'a' && c <= 'z';
    if (fn && k->fn) c = k->fn;
    else if (sym && k->sym) c = k->sym;
    else if (shift && k->shift) c = k->shift;
    else if (letter && (shift != caps)) c -= 32;            /* Shift inverts CAPS */
    else if (shift && c == KEY_TAB) c = KEY_HOME;           /* Shift+Tab is Home, as on the PicoCalc */
    if (ctrl && c >= 'a' && c <= 'z') c = c - 'a' + 1;     /* Ctrl+S = 0x13, the screenshot */
    return c;
}

static void scan_task(void *arg) {
    (void) arg;
    bool state[ZQ_ROWS][ZQ_COLS] = {0};
    uint32_t changed[ZQ_ROWS][ZQ_COLS] = {0};
    int held_code = K_NONE;
    uint32_t held_since = 0, last_repeat = 0;

    for (;;) {
        uint32_t now = (uint32_t) (esp_timer_get_time() / 1000);
        bool shift = false, fn = false, sym = false, ctrl = false;
        int pressed_sw = 0;
        bool still_held = false;

        for (int r = 0; r < ZQ_ROWS; r++) {
            gpio_set_direction(row_gpio[r], GPIO_MODE_OUTPUT);
            gpio_set_level(row_gpio[r], 0);
            esp_rom_delay_us(30);
            for (int c = 0; c < ZQ_COLS; c++) {
                int sw = SWITCH[r][c];
                if (sw == 0) continue;
                bool down = gpio_get_level(col_gpio[c]) == 0;
                if (down != state[r][c] && now - changed[r][c] >= DEBOUNCE_MS) {
                    state[r][c] = down;
                    changed[r][c] = now;
                    if (down) pressed_sw = sw;
                }
                if (state[r][c]) {
                    int p = LAYOUT[sw].plain;
                    if (p == K_SHIFT) shift = true;
                    else if (p == K_FN) fn = true;
                    else if (p == K_SYM) sym = true;
                    else if (p == K_CTRL) ctrl = true;
                }
            }
            gpio_set_direction(row_gpio[r], GPIO_MODE_INPUT);       /* back to high-Z */
        }

        if (pressed_sw && LAYOUT[pressed_sw].plain == K_CAPS) caps = !caps;
        if (pressed_sw) {
            int code = translate(pressed_sw, shift, fn, sym, ctrl);
            raw_key = LAYOUT[pressed_sw].plain < K_SHIFT ? LAYOUT[pressed_sw].plain : -1;
            if (code != K_NONE) {
                xQueueSend(keys, &code, 0);
                held_code = repeats(code) ? code : K_NONE;
                held_since = last_repeat = now;
            }
        }

        /* repeat the held arrow or backspace while its key stays down */
        if (held_code != K_NONE) {
            for (int r = 0; r < ZQ_ROWS && !still_held; r++)
                for (int c = 0; c < ZQ_COLS; c++)
                    if (state[r][c] && SWITCH[r][c] &&
                        translate(SWITCH[r][c], shift, fn, sym, ctrl) == held_code) { still_held = true; break; }
            if (!still_held) held_code = K_NONE;
            else if (now - held_since >= REPEAT_DELAY_MS && now - last_repeat >= REPEAT_MS) {
                xQueueSend(keys, &held_code, 0);
                last_repeat = now;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(SCAN_MS));
    }
}

void keyboard_zq4400_start(void) {
    for (int c = 0; c < ZQ_COLS; c++) {
        gpio_reset_pin(col_gpio[c]);
        gpio_set_direction(col_gpio[c], GPIO_MODE_INPUT);
        gpio_set_pull_mode(col_gpio[c], GPIO_PULLUP_ONLY);
    }
    for (int r = 0; r < ZQ_ROWS; r++) {
        gpio_reset_pin(row_gpio[r]);
        gpio_set_direction(row_gpio[r], GPIO_MODE_INPUT);
        gpio_set_pull_mode(row_gpio[r], GPIO_FLOATING);
    }
    keys = xQueueCreate(32, sizeof(int));
    xTaskCreate(scan_task, "keyboard", 3072, NULL, 5, NULL);
}

int keyboard_zq4400_getc(void) {
    int code;
    if (keys && xQueueReceive(keys, &code, 0) == pdTRUE) return code;
    return KEY_NONE;
}

int keyboard_zq4400_raw_key(void) { return raw_key; }
