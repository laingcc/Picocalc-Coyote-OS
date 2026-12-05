#include <string.h>

#include "editor/text_edit.h"
#include "test_util.h"

static text_edit_t make(const char *text) {
    text_edit_t e;
    text_edit_init(&e);
    text_edit_set(&e, text, strlen(text));
    return e;
}

static void type(text_edit_t *e, const char *s) { while (*s) text_edit_insert(e, *s++); }

void test_text_edit(void) {
    text_edit_t e;
    int row, col;

    /* Typing, deleting. */
    text_edit_init(&e);
    type(&e, "helo");
    text_edit_left(&e); text_edit_insert(&e, 'l');
    CHECK_STR_EQ(e.text, "hello");
    CHECK(text_edit_backspace(&e));
    CHECK_STR_EQ(e.text, "helo");
    CHECK(text_edit_delete(&e));
    CHECK_STR_EQ(e.text, "hel");
    text_edit_init(&e);
    CHECK(!text_edit_backspace(&e));
    CHECK(!text_edit_delete(&e));

    /* Layout: wraps at the width and breaks at newlines. */
    e = make("abcdef\nxy");
    text_edit_locate(&e, 6, 4, &row, &col); CHECK(row == 1 && col == 2);
    text_edit_locate(&e, 7, 4, &row, &col); CHECK(row == 2 && col == 0);
    text_edit_locate(&e, 9, 4, &row, &col); CHECK(row == 2 && col == 2);

    /* Up and Down keep the column, clamping on short rows. */
    e = make("abcdef\nxy\nlonger line");
    e.cursor = 5;                                 /* column 5 of the first line */
    text_edit_down(&e, 40); CHECK(e.cursor == 9); /* "xy" ends at its newline */
    text_edit_down(&e, 40); CHECK(e.cursor == 10 + 5);
    text_edit_up(&e, 40); text_edit_up(&e, 40); CHECK(e.cursor == 5);
    text_edit_up(&e, 40); CHECK(e.cursor == 5);   /* already on the top row */
    text_edit_init(&e); text_edit_set(&e, "ab", 2); e.cursor = 1;
    text_edit_down(&e, 40); CHECK(e.cursor == 1);

    /* Line start and end. */
    e = make("one\ntwo\nthree");
    e.cursor = 5;
    text_edit_line_start(&e); CHECK(e.cursor == 4);
    text_edit_line_end(&e); CHECK(e.cursor == 7);

    /* Selection, cut, paste. */
    e = make("hello world");
    text_edit_toggle_mark(&e);
    for (int i = 0; i < 5; i++) text_edit_right(&e);
    CHECK(text_edit_is_selected(&e, 0) && text_edit_is_selected(&e, 4) && !text_edit_is_selected(&e, 5));
    CHECK(text_edit_cut(&e));
    CHECK_STR_EQ(e.text, " world");
    CHECK(e.mark < 0);
    e.cursor = e.len;
    CHECK(text_edit_paste(&e));
    CHECK_STR_EQ(e.text, " worldhello");

    /* Selecting backwards works the same, and copy leaves the text. */
    e = make("abcdef");
    e.cursor = 4; text_edit_toggle_mark(&e);
    text_edit_left(&e); text_edit_left(&e);
    CHECK(text_edit_copy(&e));
    CHECK_STR_EQ(e.text, "abcdef");
    CHECK(e.clip_len == 2 && memcmp(e.clip, "cd", 2) == 0);

    /* Without a selection, cut takes the whole line, newline included. */
    e = make("one\ntwo\nthree");
    e.cursor = 5;
    CHECK(text_edit_cut(&e));
    CHECK_STR_EQ(e.text, "one\nthree");
    CHECK(e.cursor == 4);
    e.cursor = e.len;
    CHECK(text_edit_paste(&e));
    CHECK_STR_EQ(e.text, "one\nthreetwo\n");
    text_edit_init(&e);
    CHECK(!text_edit_cut(&e));
    CHECK(!text_edit_paste(&e));

    /* Typing over a selection replaces it. */
    e = make("abcdef");
    e.cursor = 1; text_edit_toggle_mark(&e); e.cursor = 4;
    text_edit_insert(&e, 'X');
    CHECK_STR_EQ(e.text, "aXef");

    /* The buffer does not overflow. */
    text_edit_init(&e);
    for (int i = 0; i < TEXT_EDIT_MAX + 10; i++) text_edit_insert(&e, 'a');
    CHECK(e.len == TEXT_EDIT_MAX - 1);
    CHECK(!text_edit_insert(&e, 'b'));
    e.clip_len = 5; memcpy(e.clip, "12345", 5);
    CHECK(!text_edit_paste(&e));

    /* A new search includes the cursor; repeat advances and wraps. */
    e = make("foo bar foo baz");
    CHECK(text_edit_find(&e, "foo", false) && e.cursor == 0);
    CHECK(text_edit_find(&e, "foo", true) && e.cursor == 8);
    CHECK(text_edit_find(&e, "foo", true) && e.cursor == 0);
    CHECK(!text_edit_find(&e, "qux", false) && e.cursor == 0);
    CHECK(!text_edit_find(&e, "", false));

    /* The end cursor is already past the last character: do not skip byte 0. */
    e = make("aaa");
    e.cursor = e.len;
    CHECK(text_edit_find(&e, "a", true) && e.cursor == 0);
    e.cursor = e.len;
    CHECK(text_edit_find(&e, "a", false) && e.cursor == 0);
    CHECK(!text_edit_find(&e, "aaaa", false));
    e = make("aba");
    CHECK(!text_edit_find(&e, "aa", true)); /* no match across the boundary */
    e = make("");
    CHECK(!text_edit_find(&e, "a", true));

    /* Paging moves by rows. */
    e = make("a\nb\nc\nd\ne");
    text_edit_page(&e, 40, 3, 1); CHECK(e.cursor == 6);
    text_edit_page(&e, 40, 10, 1); CHECK(e.cursor == 8);
    text_edit_page(&e, 40, 2, -1); CHECK(e.cursor == 4);
}
