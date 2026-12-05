#ifndef COYOTE_TEXT_EDIT_H
#define COYOTE_TEXT_EDIT_H

#include <stdbool.h>
#include <stddef.h>

/*
 * The text editor's document: a buffer, a cursor, a selection and a clipboard,
 * with nothing about the screen except how wide a row is (for moving up and
 * down, and for locating a character).  Rows wrap at `cols` characters and a
 * newline ends a row, which is how editor/text_mode.c lays the text out.
 *
 * Selection works as in nano: set a mark, then move; what lies between the
 * mark and the cursor is selected.
 */

#define TEXT_EDIT_MAX 1024

typedef struct {
    char text[TEXT_EDIT_MAX];
    size_t len;
    size_t cursor;
    long mark;          /* -1 when nothing is being selected */
    int goal_col;       /* the column Up/Down aim for; -1 until one is set */
    char clip[TEXT_EDIT_MAX];
    size_t clip_len;
} text_edit_t;

void text_edit_init(text_edit_t *e);
/* Replace the document (the clipboard is kept); the cursor goes to the start. */
void text_edit_set(text_edit_t *e, const char *data, size_t length);

/* Typing.  Both replace the selection, if there is one. */
bool text_edit_insert(text_edit_t *e, char c);
bool text_edit_backspace(text_edit_t *e);   /* the selection, or the character before */
bool text_edit_delete(text_edit_t *e);      /* the selection, or the character after */

void text_edit_left(text_edit_t *e);
void text_edit_right(text_edit_t *e);
void text_edit_up(text_edit_t *e, int cols);
void text_edit_down(text_edit_t *e, int cols);
void text_edit_line_start(text_edit_t *e);  /* of the line (up to the newline), not the row */
void text_edit_line_end(text_edit_t *e);
void text_edit_page(text_edit_t *e, int cols, int rows, int direction);

void text_edit_toggle_mark(text_edit_t *e);
void text_edit_clear_mark(text_edit_t *e);
bool text_edit_is_selected(const text_edit_t *e, size_t index);

/* The selection, or the whole line the cursor is on, goes to the clipboard.
 * Cut also removes it.  False when there was nothing to take. */
bool text_edit_cut(text_edit_t *e);
bool text_edit_copy(text_edit_t *e);
/* Insert the clipboard at the cursor, over the selection.  False when empty
 * or when it would not fit. */
bool text_edit_paste(text_edit_t *e);

/* Search forward from the cursor (or just after it when repeating), wrapping
 * at the end of the document. */
bool text_edit_find(text_edit_t *e, const char *needle, bool repeat);

/* Where character `index` sits (index == len is the end); the screen row and
 * column, counting from the top of the document. */
void text_edit_locate(const text_edit_t *e, size_t index, int cols, int *row, int *col);

#endif
