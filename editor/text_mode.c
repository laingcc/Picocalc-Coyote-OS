#include "editor/text_mode.h"
#include "lcdspi.h"
#include "keyboard_definition.h"
#include "UI/ui.h"
#include "platform/platform.h"
#include "storage/file_store.h"
#include "editor/text_edit.h"
#include "script/script_mode.h"
#include <string.h>
#include <stdio.h>

#define COYOTE_DIR "/coyote"
#define CELL_W 8
#define CELL_H 12
#define MAX_COLS (GFX_MAX_WIDTH / CELL_W)
#define MAX_ROWS (GFX_MAX_HEIGHT / CELL_H)
#define BLINK_MS 500u
#define SEARCH_MAX 32

/* Control keys, nano's where the keyboard allows (Ctrl+S is the screenshot). */
#define CTRL(letter) ((letter) - 'A' + 1)

static text_edit_t doc;
static char last_search[SEARCH_MAX];
static char current_name[40];   /* the file being edited; empty for a new document */
static int top_row;          /* the document row at the top of the text area */
static bool cursor_on = true;
static uint32_t blink_started;

/* What is on screen, one entry per character cell: the character and what it
 * is drawn as.  Only cells that differ are sent to the display, which is what
 * keeps typing from flashing. */
enum { LOOK_TEXT, LOOK_SELECTED, LOOK_CURSOR, LOOK_BAR };
static uint16_t shown[MAX_ROWS][MAX_COLS];
static uint16_t wanted[MAX_ROWS][MAX_COLS];
#define CELL(ch, look) ((uint16_t)(((look) << 8) | (unsigned char)(ch)))
#define CELL_INVALID 0xFFFFu

static int cols(void) { int c = LCD_WIDTH / CELL_W; return c > MAX_COLS ? MAX_COLS : c; }
static int rows(void) { int r = LCD_HEIGHT / CELL_H; return r > MAX_ROWS ? MAX_ROWS : r; }
/* The header takes the first row and the shortcut bar the last. */
static int text_rows(void) { return rows() - 2; }

static void ensure_doc(void) {
    static bool ready;
    if (!ready) { text_edit_init(&doc); ready = true; }
}

static void put_text(int row, int col, const char *text, int look) {
    for (int i = 0; text[i] && col + i < cols(); i++) wanted[row][col + i] = CELL(text[i], look);
}

static void compose(void) {
    int width = cols(), height = rows(), area = text_rows(), cur_row, cur_col, row = 0, col = 0;

    for (int r = 0; r < height; r++)
        for (int c = 0; c < width; c++) wanted[r][c] = CELL(' ', r == 0 || r == height - 1 ? LOOK_BAR : LOOK_TEXT);

    text_edit_locate(&doc, doc.cursor, width, &cur_row, &cur_col);
    if (cur_row < top_row) top_row = cur_row;
    if (cur_row >= top_row + area) top_row = cur_row - area + 1;
    if (top_row < 0) top_row = 0;

    for (size_t i = 0u; i <= doc.len; i++) {
        bool newline = i < doc.len && doc.text[i] == '\n';
        int shown_row = row - top_row;
        if (shown_row >= 0 && shown_row < area) {
            char ch = i == doc.len || newline ? ' ' : doc.text[i];
            int look = i == doc.cursor && cursor_on ? LOOK_CURSOR
                     : text_edit_is_selected(&doc, i) ? LOOK_SELECTED : LOOK_TEXT;
            if (ch < 32 || ch > 126) ch = '?';
            wanted[1 + shown_row][col] = CELL(ch, look);
        }
        if (i == doc.len) break;
        if (newline) { row++; col = 0; }
        else if (++col >= width) { row++; col = 0; }
        if (row - top_row >= area) break;
    }

    put_text(0, 0, "F1:Open F5:Save F6:New", LOOK_BAR);
    if (doc.mark >= 0) put_text(0, width - 4, "MARK", LOOK_BAR);
    put_text(height - 1, 0, "^T Mark ^K Cut ^C Copy ^U Paste ^G Help", LOOK_BAR);
}

static void paint(void) {
    for (int r = 0; r < rows(); r++) {
        for (int c = 0; c < cols(); c++) {
            uint16_t cell = wanted[r][c];
            int fg = BLACK, bg = WHITE;
            if (cell == shown[r][c]) continue;
            switch (cell >> 8) {
                case LOOK_SELECTED: fg = WHITE; bg = GRAY; break;
                case LOOK_CURSOR:
                case LOOK_BAR: fg = WHITE; bg = BLACK; break;
                default: break;
            }
            lcd_print_char_at(fg, bg, (char)(cell & 0xFF), 0, c * CELL_W, r * CELL_H);
            shown[r][c] = cell;
        }
    }
}

static void render(void) { compose(); paint(); }

/* Any edit or movement shows the cursor at once and restarts its blink. */
static void touch(void) {
    cursor_on = true;
    blink_started = plat_millis();
    render();
}

void text_mode_redraw() {
    ensure_doc();
    lcd_clear();
    memset(shown, 0xFF, sizeof(shown));
    touch();
}

static bool save_file(const char* name) {
    char path[FILE_STORE_PATH_CAPACITY], file[40];
    /* A name with an extension (notes.lua) is kept; otherwise it is text. */
    if (strchr(name, '.') != NULL) snprintf(file, sizeof(file), "%s", name);
    else snprintf(file, sizeof(file), "%s.txt", name);
    if (file_store_path(path, COYOTE_DIR, file) != 0 ||
        file_store_write_atomic(path, doc.text, doc.len) != 0) return false;
    /* Later saves offer this name, so Save as keeps working on the same file. */
    snprintf(current_name, sizeof(current_name), "%s", file);
    return true;
}

static bool load_file(const char* name) {
    char path[FILE_STORE_PATH_CAPACITY], data[TEXT_EDIT_MAX];
    FILE *f = file_store_path(path, COYOTE_DIR, name) == 0 ? file_store_open(path) : NULL;
    size_t length;
    if (!f) return false;
    length = fread(data, 1, TEXT_EDIT_MAX - 1, f);
    fclose(f);
    text_edit_set(&doc, data, length);
    top_row = 0;
    snprintf(current_name, sizeof(current_name), "%s", name);
    return true;
}

static void show_help(void) {
    static const char *const lines[] = {
        "Moving",
        "  Arrows        move the cursor",
        "  Ctrl+A / E    start / end of line",
        "  Ctrl+Y / V    page up / down",
        "  Ctrl+W        search (again: next match)",
        "  Ctrl+R        run this text as a Lua script",
        "",
        "Selecting, cutting and pasting",
        "  Ctrl+T        start selecting; move the",
        "                cursor to extend it. Press",
        "                again or Esc to stop.",
        "  Ctrl+K        cut the selection, or the",
        "                whole line if none",
        "  Ctrl+C        copy (same, without cutting)",
        "  Ctrl+U        paste at the cursor",
        "  Typing over a selection replaces it.",
        "",
        "Editing",
        "  Backspace     delete before the cursor",
        "  Del           delete after the cursor",
        "",
        "Files and menus",
        "  F1            open a file",
        "  F5            save as (in /coyote)",
        "  F6            new, empty document",
        "  Home          switch mode",
        "  F10           global settings",
        "  Ctrl+G        this help",
    };
    ui_show_help_page(" TEXT EDITOR HELP ", lines, (int)(sizeof(lines) / sizeof(lines[0])));
}

static void search(void) {
    char term[SEARCH_MAX];

    strcpy(term, last_search);
    if (!ui_show_input_dialog(" SEARCH ", term, sizeof(term), UI_INPUT_ANY_CHAR) ||
        term[0] == '\0') return;
    bool repeat = strcmp(term, last_search) == 0;
    strcpy(last_search, term);
    if (!text_edit_find(&doc, term, repeat)) ui_show_notice("Not found");
}

/* Blink the cursor while idle. */
static void idle(void) {
    bool on = ((plat_millis() - blink_started) / BLINK_MS) % 2u == 0u;
    if (on == cursor_on) return;
    cursor_on = on;
    render();
}

void text_mode_handle_input(int c) {
    char fname[32];

    ensure_doc();
    if (c == KEY_NONE || c == -1) { idle(); return; }
    switch (c) {
        case KEY_F1:
            if (ui_show_file_menu(COYOTE_DIR, fname, sizeof(fname))) load_file(fname);
            text_mode_redraw();
            return;
        case KEY_F5:
            if (ui_show_save_prompt_with(current_name, fname, sizeof(fname))) save_file(fname);
            text_mode_redraw();
            return;
        case KEY_F6:
            text_edit_set(&doc, "", 0u);
            top_row = 0;
            current_name[0] = '\0';
            text_mode_redraw();
            return;
        case CTRL('G'): show_help(); text_mode_redraw(); return;
        case CTRL('R'):
            script_mode_run_source(doc.text, doc.len, "editor");
            text_mode_redraw();
            return;
        case CTRL('W'): search(); text_mode_redraw(); return;
        case KEY_BACKSPACE: text_edit_backspace(&doc); break;
        case KEY_DEL: text_edit_delete(&doc); break;
        case KEY_ENTER: text_edit_insert(&doc, '\n'); break;
        case KEY_LEFT: text_edit_left(&doc); break;
        case KEY_RIGHT: text_edit_right(&doc); break;
        case KEY_UP: text_edit_up(&doc, cols()); break;
        case KEY_DOWN: text_edit_down(&doc, cols()); break;
        case KEY_ESC: text_edit_clear_mark(&doc); break;
        case CTRL('A'): text_edit_line_start(&doc); break;
        case CTRL('E'): text_edit_line_end(&doc); break;
        case CTRL('Y'): text_edit_page(&doc, cols(), text_rows(), -1); break;
        case CTRL('V'): text_edit_page(&doc, cols(), text_rows(), 1); break;
        case CTRL('T'): text_edit_toggle_mark(&doc); break;
        case CTRL('K'): text_edit_cut(&doc); break;
        case CTRL('C'): text_edit_copy(&doc); break;
        case CTRL('U'): text_edit_paste(&doc); break;
        default:
            if (c >= 32 && c < 127) text_edit_insert(&doc, (char)c);
            else return;
    }
    touch();
}
