#include "editor/text_edit.h"

#include <string.h>

void text_edit_init(text_edit_t *e) {
    memset(e, 0, sizeof(*e));
    e->mark = -1;
    e->goal_col = -1;
}

void text_edit_set(text_edit_t *e, const char *data, size_t length) {
    if (length >= TEXT_EDIT_MAX) length = TEXT_EDIT_MAX - 1u;
    memcpy(e->text, data, length);
    e->text[length] = '\0';
    e->len = length;
    e->cursor = 0u;
    e->mark = -1;
    e->goal_col = -1;
}

static void selection(const text_edit_t *e, size_t *from, size_t *to) {
    if (e->mark < 0) { *from = *to = e->cursor; return; }
    if ((size_t)e->mark < e->cursor) { *from = (size_t)e->mark; *to = e->cursor; }
    else { *from = e->cursor; *to = (size_t)e->mark; }
}

static void remove_range(text_edit_t *e, size_t from, size_t to) {
    memmove(&e->text[from], &e->text[to], e->len - to + 1u);
    e->len -= to - from;
    e->cursor = from;
    e->mark = -1;
    e->goal_col = -1;
}

static bool remove_selection(text_edit_t *e) {
    size_t from, to;

    selection(e, &from, &to);
    if (from == to) { e->mark = -1; return false; }
    remove_range(e, from, to);
    return true;
}

static bool insert_bytes(text_edit_t *e, const char *data, size_t length) {
    size_t from, to;

    selection(e, &from, &to);
    if (e->len - (to - from) + length >= TEXT_EDIT_MAX) return false;
    remove_selection(e);
    memmove(&e->text[e->cursor + length], &e->text[e->cursor], e->len - e->cursor + 1u);
    memcpy(&e->text[e->cursor], data, length);
    e->len += length;
    e->cursor += length;
    e->goal_col = -1;
    return true;
}

bool text_edit_insert(text_edit_t *e, char c) { return insert_bytes(e, &c, 1u); }

bool text_edit_backspace(text_edit_t *e) {
    if (remove_selection(e)) return true;
    if (e->cursor == 0u) return false;
    remove_range(e, e->cursor - 1u, e->cursor);
    return true;
}

bool text_edit_delete(text_edit_t *e) {
    if (remove_selection(e)) return true;
    if (e->cursor >= e->len) return false;
    remove_range(e, e->cursor, e->cursor + 1u);
    return true;
}

void text_edit_left(text_edit_t *e) { if (e->cursor > 0u) e->cursor--; e->goal_col = -1; }
void text_edit_right(text_edit_t *e) { if (e->cursor < e->len) e->cursor++; e->goal_col = -1; }

void text_edit_locate(const text_edit_t *e, size_t index, int cols, int *row, int *col) {
    int r = 0, c = 0;

    for (size_t i = 0u; i < index && i < e->len; i++) {
        if (e->text[i] == '\n') { r++; c = 0; }
        else if (++c >= cols) { r++; c = 0; }
    }
    *row = r;
    *col = c;
}

/* The index on screen row `target` nearest to column `goal` without passing it;
 * -1 when the document has no such row. */
static long index_on_row(const text_edit_t *e, int cols, int target, int goal) {
    long best = -1;
    int r = 0, c = 0;

    for (size_t i = 0u; i <= e->len; i++) {
        if (r == target && c <= goal) best = (long)i;
        if (r > target) break;
        if (i == e->len) break;
        if (e->text[i] == '\n') { r++; c = 0; }
        else if (++c >= cols) { r++; c = 0; }
    }
    return best;
}

static void move_rows(text_edit_t *e, int cols, int delta) {
    int row, col;
    long target;

    text_edit_locate(e, e->cursor, cols, &row, &col);
    if (e->goal_col < 0) e->goal_col = col;
    if (row + delta < 0) return;
    target = index_on_row(e, cols, row + delta, e->goal_col);
    if (target >= 0) e->cursor = (size_t)target;
}

void text_edit_up(text_edit_t *e, int cols) { move_rows(e, cols, -1); }
void text_edit_down(text_edit_t *e, int cols) { move_rows(e, cols, 1); }

void text_edit_page(text_edit_t *e, int cols, int rows, int direction) {
    for (int i = 0; i < rows; i++) {
        size_t before = e->cursor;
        move_rows(e, cols, direction < 0 ? -1 : 1);
        if (e->cursor == before) break;
    }
}

static size_t line_start(const text_edit_t *e, size_t index) {
    while (index > 0u && e->text[index - 1u] != '\n') index--;
    return index;
}

static size_t line_end(const text_edit_t *e, size_t index) {
    while (index < e->len && e->text[index] != '\n') index++;
    return index;
}

void text_edit_line_start(text_edit_t *e) { e->cursor = line_start(e, e->cursor); e->goal_col = -1; }
void text_edit_line_end(text_edit_t *e) { e->cursor = line_end(e, e->cursor); e->goal_col = -1; }

void text_edit_toggle_mark(text_edit_t *e) { e->mark = e->mark < 0 ? (long)e->cursor : -1; }
void text_edit_clear_mark(text_edit_t *e) { e->mark = -1; }

bool text_edit_is_selected(const text_edit_t *e, size_t index) {
    size_t from, to;

    selection(e, &from, &to);
    return index >= from && index < to;
}

/* The range a cut or copy takes: the selection, else the cursor's line with
 * its newline. */
static bool clip_range(const text_edit_t *e, size_t *from, size_t *to) {
    selection(e, from, to);
    if (*from == *to) {
        *from = line_start(e, e->cursor);
        *to = line_end(e, e->cursor);
        if (*to < e->len) (*to)++;
    }
    return *to > *from;
}

bool text_edit_copy(text_edit_t *e) {
    size_t from, to;

    if (!clip_range(e, &from, &to)) return false;
    memcpy(e->clip, &e->text[from], to - from);
    e->clip_len = to - from;
    e->mark = -1;
    return true;
}

bool text_edit_cut(text_edit_t *e) {
    size_t from, to;

    if (!clip_range(e, &from, &to)) return false;
    memcpy(e->clip, &e->text[from], to - from);
    e->clip_len = to - from;
    remove_range(e, from, to);
    return true;
}

bool text_edit_paste(text_edit_t *e) {
    return e->clip_len > 0u && insert_bytes(e, e->clip, e->clip_len);
}

bool text_edit_find(text_edit_t *e, const char *needle, bool repeat) {
    size_t n = strlen(needle);

    if (n == 0u || n > e->len) return false;
    size_t at = e->cursor;
    if (repeat && at < e->len) at++;
    for (size_t checked = 0u; checked < e->len; checked++) {
        if (at == e->len) at = 0u;
        if (at + n <= e->len && memcmp(&e->text[at], needle, n) == 0) {
            e->cursor = at;
            e->mark = -1;
            e->goal_col = -1;
            return true;
        }
        at++;
    }
    return false;
}
