#include "script/console.h"

#include <string.h>

#include "keyboard_definition.h"

static void new_line(console_t *c) {
    c->head = (c->head + 1) % CONSOLE_LINES;
    if (c->used < CONSOLE_LINES) c->used++;
    memset(c->lines[c->head], 0, sizeof(c->lines[c->head]));
    c->col = 0;
}

void console_init(console_t *console, int cols) {
    memset(console, 0, sizeof(*console));
    console->cols = cols < 1 ? 1 : cols > CONSOLE_COLS_MAX ? CONSOLE_COLS_MAX : cols;
    console->used = 1;
    console->history_pos = -1;
}

void console_print(console_t *c, const char *text) {
    for (; *text; text++) {
        char ch = *text;
        if (ch == '\n') { new_line(c); continue; }
        if (ch == '\r') continue;
        if (ch < 32 || ch > 126) ch = '?';
        if (c->col >= c->cols) new_line(c);
        c->lines[c->head][c->col++] = ch;
        c->lines[c->head][c->col] = '\0';
    }
}

void console_begin_input(console_t *c, const char *prompt) {
    /* The line being written ends before the prompt starts. */
    if (c->col > 0) new_line(c);
    strncpy(c->prompt, prompt != NULL ? prompt : "", CONSOLE_PROMPT_MAX);
    c->prompt[CONSOLE_PROMPT_MAX] = '\0';
    c->input[0] = '\0';
    c->length = c->cursor = 0;
    c->history_pos = -1;
    c->inputting = true;
}

static void set_input(console_t *c, const char *text) {
    strncpy(c->input, text, CONSOLE_INPUT_MAX);
    c->input[CONSOLE_INPUT_MAX] = '\0';
    c->length = (int)strlen(c->input);
    c->cursor = c->length;
}

static void remember(console_t *c) {
    if (c->length == 0 || (c->history_count > 0 && strcmp(c->history[0], c->input) == 0)) return;
    memmove(c->history[1], c->history[0], sizeof(c->history[0]) * (CONSOLE_HISTORY - 1));
    memcpy(c->history[0], c->input, (size_t)c->length + 1u);
    if (c->history_count < CONSOLE_HISTORY) c->history_count++;
}

console_key_t console_key(console_t *c, int key) {
    if (!c->inputting) return CONSOLE_KEY_NONE;
    switch (key) {
        case KEY_ENTER:
            remember(c);
            console_print(c, c->prompt);
            console_print(c, c->input);
            console_print(c, "\n");
            c->inputting = false;
            return CONSOLE_KEY_SUBMIT;
        case KEY_ESC:
            if (c->length == 0) return CONSOLE_KEY_CANCEL;
            c->input[0] = '\0';
            c->length = c->cursor = 0;
            c->history_pos = -1;
            return CONSOLE_KEY_NONE;
        case KEY_BACKSPACE:
            if (c->cursor > 0) {
                memmove(&c->input[c->cursor - 1], &c->input[c->cursor], (size_t)(c->length - c->cursor) + 1u);
                c->cursor--;
                c->length--;
            }
            return CONSOLE_KEY_NONE;
        case KEY_DEL:
            if (c->cursor < c->length) {
                memmove(&c->input[c->cursor], &c->input[c->cursor + 1], (size_t)(c->length - c->cursor));
                c->length--;
            }
            return CONSOLE_KEY_NONE;
        case KEY_LEFT: if (c->cursor > 0) c->cursor--; return CONSOLE_KEY_NONE;
        case KEY_RIGHT: if (c->cursor < c->length) c->cursor++; return CONSOLE_KEY_NONE;
        case 1: c->cursor = 0; return CONSOLE_KEY_NONE;                 /* Ctrl+A */
        case 5: c->cursor = c->length; return CONSOLE_KEY_NONE;         /* Ctrl+E */
        case KEY_UP:
            if (c->history_pos + 1 < c->history_count) set_input(c, c->history[++c->history_pos]);
            return CONSOLE_KEY_NONE;
        case KEY_DOWN:
            if (c->history_pos > 0) set_input(c, c->history[--c->history_pos]);
            else if (c->history_pos == 0) { c->history_pos = -1; set_input(c, ""); }
            return CONSOLE_KEY_NONE;
        default:
            if (key >= 32 && key < 127 && c->length < CONSOLE_INPUT_MAX) {
                memmove(&c->input[c->cursor + 1], &c->input[c->cursor], (size_t)(c->length - c->cursor) + 1u);
                c->input[c->cursor++] = (char)key;
                c->length++;
            }
            return CONSOLE_KEY_NONE;
    }
}

const char *console_input(const console_t *c) { return c->input; }

void console_compose(const console_t *c, int rows, char chars[][CONSOLE_COLS_MAX], int cursor_cell[2]) {
    int width = c->cols, row = rows - 1, line = c->head;

    for (int r = 0; r < rows; r++) memset(chars[r], ' ', CONSOLE_COLS_MAX);
    if (cursor_cell != NULL) cursor_cell[0] = cursor_cell[1] = -1;

    if (c->inputting) {
        /* The prompt, then as much of the input as fits with the cursor in view. */
        int plen = (int)strlen(c->prompt), room = width - plen, start = 0;
        if (room < 1) room = 1;
        if (c->cursor >= room) start = c->cursor - room + 1;
        memcpy(chars[row], c->prompt, (size_t)plen < (size_t)width ? (size_t)plen : (size_t)width);
        for (int i = 0; i < room && start + i < c->length; i++) chars[row][plen + i] = c->input[start + i];
        if (cursor_cell != NULL) { cursor_cell[0] = row; cursor_cell[1] = plen + (c->cursor - start); }
        row--;
        /* The line still being written sits just above the input unless empty. */
        if (c->col == 0 && c->lines[line][0] == '\0') line = (line + CONSOLE_LINES - 1) % CONSOLE_LINES;
    }
    for (int shown = c->inputting && c->col == 0 && c->lines[c->head][0] == '\0' ? 1 : 0;
         row >= 0 && shown < c->used; row--, shown++) {
        const char *text = c->lines[line];
        size_t n = strlen(text);
        memcpy(chars[row], text, n < (size_t)width ? n : (size_t)width);
        line = (line + CONSOLE_LINES - 1) % CONSOLE_LINES;
    }
}
