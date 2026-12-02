#include <string.h>

#include "keyboard_definition.h"
#include "script/console.h"
#include "test_util.h"

static char grid[26][CONSOLE_COLS_MAX];

static int row_is(int row, const char *text) {
    size_t n = strlen(text);
    if (n > CONSOLE_COLS_MAX) return 0;
    for (size_t i = 0u; i < CONSOLE_COLS_MAX; i++) {
        char want = i < n ? text[i] : ' ';
        if (grid[row][i] != want) return 0;
    }
    return 1;
}

static void type(console_t *c, const char *text) { while (*text) console_key(c, (unsigned char)*text++); }

void test_console(void) {
    static console_t c;
    int cursor[2];

    console_init(&c, 10);
    console_print(&c, "hello\nworld");
    console_compose(&c, 4, grid, cursor);
    CHECK(row_is(3, "world") && row_is(2, "hello") && row_is(1, "") && cursor[0] == -1);

    /* Long lines wrap at the width; odd characters show as '?'. */
    console_print(&c, "\n0123456789ABCDE\ttab");
    console_compose(&c, 4, grid, cursor);
    CHECK(row_is(3, "ABCDE?tab") && row_is(2, "0123456789") && row_is(1, "world") && row_is(0, "hello"));

    /* Scrolling keeps the newest lines and drops the oldest. */
    console_init(&c, 10);
    for (int i = 0; i < 200; i++) {
        char text[16];
        text[0] = (char)('a' + i % 26);
        text[1] = '\n';
        text[2] = '\0';
        console_print(&c, text);
    }
    CHECK(c.used == CONSOLE_LINES);
    console_compose(&c, 3, grid, NULL);
    CHECK(row_is(1, "r") && row_is(0, "q"));            /* the newest is 199 % 26 = 17: 'r'; below it the empty line */
    CHECK(row_is(2, ""));

    /* Input: typing, editing, the cursor, the prompt. */
    console_init(&c, 10);
    console_print(&c, "ready");
    console_begin_input(&c, "> ");
    type(&c, "abc");
    CHECK_STR_EQ(console_input(&c), "abc");
    console_compose(&c, 3, grid, cursor);
    CHECK(row_is(2, "> abc") && row_is(1, "ready") && cursor[0] == 2 && cursor[1] == 5);
    console_key(&c, KEY_LEFT);
    console_key(&c, KEY_LEFT);
    type(&c, "X");
    CHECK_STR_EQ(console_input(&c), "aXbc");
    console_key(&c, KEY_BACKSPACE);
    CHECK_STR_EQ(console_input(&c), "abc");
    console_key(&c, KEY_DEL);
    CHECK_STR_EQ(console_input(&c), "ac");
    console_key(&c, 1);                                   /* Ctrl+A */
    type(&c, "<");
    console_key(&c, 5);                                   /* Ctrl+E */
    type(&c, ">");
    CHECK_STR_EQ(console_input(&c), "<ac>");

    /* A line longer than the room scrolls so the cursor stays in view. */
    console_init(&c, 10);
    console_begin_input(&c, "> ");
    type(&c, "0123456789ABCDEF");
    console_compose(&c, 2, grid, cursor);
    CHECK(cursor[1] == 9 && row_is(1, "> 9ABCDEF"));

    /* Enter submits, echoes the line and keeps it in the history. */
    console_init(&c, 20);
    console_begin_input(&c, "> ");
    type(&c, "1+1");
    CHECK(console_key(&c, KEY_ENTER) == CONSOLE_KEY_SUBMIT);
    CHECK_STR_EQ(console_input(&c), "1+1");
    CHECK(!c.inputting);
    console_print(&c, "2\n");
    console_begin_input(&c, "> ");
    console_compose(&c, 4, grid, NULL);
    CHECK(row_is(3, "> ") && row_is(2, "2") && row_is(1, "> 1+1"));
    type(&c, "x");
    CHECK(console_key(&c, KEY_ENTER) == CONSOLE_KEY_SUBMIT);
    console_begin_input(&c, "> ");
    console_key(&c, KEY_UP);
    CHECK_STR_EQ(console_input(&c), "x");
    console_key(&c, KEY_UP);
    CHECK_STR_EQ(console_input(&c), "1+1");
    console_key(&c, KEY_UP);
    CHECK_STR_EQ(console_input(&c), "1+1");               /* the oldest stays put */
    console_key(&c, KEY_DOWN);
    CHECK_STR_EQ(console_input(&c), "x");
    console_key(&c, KEY_DOWN);
    CHECK_STR_EQ(console_input(&c), "");

    /* Esc clears what is typed, and on an empty line asks to leave. */
    type(&c, "abc");
    CHECK(console_key(&c, KEY_ESC) == CONSOLE_KEY_NONE);
    CHECK_STR_EQ(console_input(&c), "");
    CHECK(console_key(&c, KEY_ESC) == CONSOLE_KEY_CANCEL);

    /* The same line twice in a row is kept once; an empty line not at all. */
    console_init(&c, 20);
    console_begin_input(&c, "> ");
    type(&c, "same");
    console_key(&c, KEY_ENTER);
    console_begin_input(&c, "> ");
    type(&c, "same");
    console_key(&c, KEY_ENTER);
    console_begin_input(&c, "> ");
    console_key(&c, KEY_ENTER);
    CHECK(c.history_count == 1);

    /* The input line stops at its limit. */
    console_init(&c, 40);
    console_begin_input(&c, "> ");
    for (int i = 0; i < CONSOLE_INPUT_MAX + 20; i++) console_key(&c, 'z');
    CHECK(strlen(console_input(&c)) == CONSOLE_INPUT_MAX);

    /* Keys when no line is being read do nothing. */
    console_init(&c, 10);
    CHECK(console_key(&c, 'a') == CONSOLE_KEY_NONE);
    CHECK_STR_EQ(console_input(&c), "");
}
