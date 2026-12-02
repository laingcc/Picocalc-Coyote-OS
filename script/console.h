#ifndef COYOTE_SCRIPT_CONSOLE_H
#define COYOTE_SCRIPT_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>

/*
 * A scrolling text console with one line of input at the bottom: the screen a
 * script prints to and a REPL types into.  It knows nothing of the display;
 * console_compose fills a grid of characters that the caller paints.
 *
 * Output wraps at the width and scrolls: the last CONSOLE_LINES lines are
 * kept.  The input line has a prompt, a cursor that moves, and a history of
 * what was entered.
 */

#define CONSOLE_COLS_MAX 40
#define CONSOLE_LINES 96
#define CONSOLE_INPUT_MAX 120
#define CONSOLE_HISTORY 8
#define CONSOLE_PROMPT_MAX 8

typedef struct {
    char lines[CONSOLE_LINES][CONSOLE_COLS_MAX + 1];
    int cols;
    int head;        /* index of the line being written */
    int used;        /* lines in use, the one being written included */
    int col;         /* where the next character goes in it */

    bool inputting;
    char prompt[CONSOLE_PROMPT_MAX + 1];
    char input[CONSOLE_INPUT_MAX + 1];
    int length;
    int cursor;
    char history[CONSOLE_HISTORY][CONSOLE_INPUT_MAX + 1];
    int history_count;   /* entries kept, newest at history[0] */
    int history_pos;     /* -1 when not browsing; else the entry shown */
} console_t;

void console_init(console_t *console, int cols);

/* Add text.  A newline ends the line; a line that reaches the width wraps.
 * Anything that is not printable ASCII shows as '?'. */
void console_print(console_t *console, const char *text);

/* Start reading a line, with this prompt and an empty input. */
void console_begin_input(console_t *console, const char *prompt);

typedef enum {
    CONSOLE_KEY_NONE = 0,   /* nothing the caller need act on */
    CONSOLE_KEY_SUBMIT,     /* Enter: the line is in console_input() */
    CONSOLE_KEY_CANCEL      /* Esc with nothing typed */
} console_key_t;

/* Feed a key (a code from keyboard_definition.h).  Esc clears what is typed;
 * Esc on an empty line is CANCEL.  Enter on a line adds it to the history,
 * echoes it above and ends the input. */
console_key_t console_key(console_t *console, int key);

const char *console_input(const console_t *console);

/*
 * Fill chars[rows][cols] with what the screen shows: the newest output above
 * the input line, which is last while inputting.  When cursor_cell is not
 * NULL it receives the input cursor's row and column, or -1, -1 when there is
 * none to show.
 */
void console_compose(const console_t *console, int rows, char chars[][CONSOLE_COLS_MAX], int cursor_cell[2]);

#endif
