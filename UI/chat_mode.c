#include "chat_mode.h"
#include "ui.h"
#include "lcdspi.h"
#include "keyboard_definition.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>
#include "services/app_services.h"
#include "ai/chat_layout.h"
#include "ai/chat_model.h"
#include "ai/chat_request.h"
#include "ai/chat_settings.h"
#include "ai/config_store.h"
#include "ai/conv_store.h"
#include "time/time_service.h"
#include "agent/agent_tools.h"
#include "script/script_mode.h"

#define COLS (LCD_WIDTH / 8)
/* The widest screen's columns: what buffers are sized for. */
#define MAX_COLS (GFX_MAX_WIDTH / 8)
#define ROW_H 12
#define STATUS_ROW 0
#define TRANSCRIPT_ROW 1
#define TRANSCRIPT_ROWS 22
#define COMPOSER_ROW (TRANSCRIPT_ROW + TRANSCRIPT_ROWS)
#define COMPOSER_ROWS 3
#define GUTTER 2
#define TEXT_COLS (COLS - GUTTER)
#define SCROLL_STEP 4
#define STREAM_REDRAW_MS 100
#define NOTE_MAX 30
#define CONFIG_DIR "/coyote"

/* All chat state is static: the transcript alone is ~36 KB. */
static chat_model_t chat;
static chat_request_measure_t measure;
static ai_config_t config;  /* the applied settings */
static ai_config_t draft;   /* settings being edited; wiped when the menu closes */
static char note[NOTE_MAX + 1];
static char status_drawn[MAX_COLS + 1];
static char setting_labels[CHAT_SETTING_COUNT + 1][32];
static char scan_labels[WIFI_SCAN_MAX_NETWORKS][32];
static char choice_labels[1 + AI_CONFIG_CLOUD_MAX][32]; /* provider or model choices */
static char conv_titles[CONV_STORE_MAX_CONVERSATIONS][CONV_STORE_TITLE_MAX + 1u];
static char conv_labels[CONV_STORE_MAX_CONVERSATIONS][CONV_STORE_TITLE_MAX + 3u];
static const char *conv_label_ptrs[CONV_STORE_MAX_CONVERSATIONS];
static size_t scroll;       /* rows scrolled back from the newest line */
static uint32_t transcript_drawn_ms;
static bool transcript_dirty, composer_dirty;
/* The agent: a finished reply may hold a script to run (see agent/agent_tools.h). */
static bool agent_pending;  /* a reply has finished and not been looked at yet */
static int agent_steps;     /* scripts run for the user's latest message */

static void sync_with_transport(void);

static void set_note(const char *text) { snprintf(note, sizeof(note), "%s", text); }

static void draw_cells(int row, int col, const char *text, size_t len, int width, int fg, int bg) {
    for (int i = 0; i < width; i++) {
        char ch = (size_t)i < len ? text[i] : ' ';
        if (ch < 32 || ch > 126) ch = '?';
        lcd_print_char_at(fg, bg, ch, 0, (col + i) * 8, row * ROW_H);
    }
}

static const char *wifi_label(void) {
    switch (app_services_wifi_state()) {
        case WIFI_STATE_OFF: return "off";
        case WIFI_STATE_NEEDS_CONFIG: return "no SSID";
        case WIFI_STATE_CONNECTING: return "joining";
        case WIFI_STATE_ONLINE: return "online";
        case WIFI_STATE_BACKOFF: return "retry";
        default: return app_services_wifi_error() == WIFI_ERROR_AUTH ? "bad auth" : "error";
    }
}

/* The left of the status line: Wi-Fi state, then the model and what the chat
 * is doing.  A note (usually an error) takes the model's place so it is not
 * cut short. */
static void format_status_text(char *line, size_t capacity) {
    if (note[0]) snprintf(line, capacity, "%-8s %s", wifi_label(), note);
    else snprintf(line, capacity, "%-8s %.13s %s", wifi_label(), config.model[0] ? config.model : "(no model)",
                  chat_model_is_streaming(&chat) ? "streaming" : "F5:menu");
}

/* Pad line out to COLS and put the clock (local time) at its right edge,
 * unless the text is long enough to need the room. */
static void place_status_clock(char *line) {
    char clock[TIME_SYNC_LABEL_CAPACITY];
    size_t len = strlen(line), clock_len;

    time_service_label(config.utc_offset_minutes, clock, sizeof(clock));
    clock_len = strlen(clock);
    if (len + 1 + clock_len > COLS) return;
    memset(line + len, ' ', COLS - len);
    memcpy(line + COLS - clock_len, clock, clock_len + 1);
}

static void draw_status(bool force) {
    char line[MAX_COLS + 1];

    format_status_text(line, sizeof(line));
    place_status_clock(line);
    if (!force && strcmp(line, status_drawn) == 0) return;
    strcpy(status_drawn, line);
    draw_cells(STATUS_ROW, 0, line, strlen(line), COLS, WHITE, GRAY);
}

/* Rows a message occupies: its wrapped text, plus one marker row when the
 * reply is still empty ("...") or was cut short ("[incomplete]"). */
static size_t message_rows(const chat_message_t *m) {
    size_t rows = chat_layout_count_lines(m->text, m->length, TEXT_COLS);
    return rows + ((m->partial || m->length == 0) ? 1 : 0);
}

static void draw_transcript(void) {
    size_t count = chat_model_message_count(&chat), total = 0, row = 0, first, max_scroll;
    int drawn = 0;

    if (count == 0) {
        static const char *const hint[] = {"Coyote chat", "", "Type a message; Enter sends it.",
                                           "Esc cancels a reply.  Up/Down scroll.", "F5: model, Wi-Fi and settings."};
        for (int i = 0; i < TRANSCRIPT_ROWS; i++) {
            const char *text = i < 5 ? hint[i] : "";
            draw_cells(TRANSCRIPT_ROW + i, 0, text, strlen(text), COLS, GRAY, BLACK);
        }
        transcript_dirty = false;
        return;
    }

    for (size_t i = 0; i < count; i++) total += message_rows(chat_model_message_at(&chat, i));
    max_scroll = total > TRANSCRIPT_ROWS ? total - TRANSCRIPT_ROWS : 0;
    if (scroll > max_scroll) scroll = max_scroll;
    first = max_scroll - scroll;

    for (size_t i = 0; i < count && drawn < TRANSCRIPT_ROWS; i++) {
        const chat_message_t *m = chat_model_message_at(&chat, i);
        bool user = m->role == CHAT_ROLE_USER;
        int fg = user ? CYAN : WHITE;
        size_t offset = 0;
        bool lead = true;
        while (offset < m->length && drawn < TRANSCRIPT_ROWS) {
            size_t len, next = chat_layout_next_line(m->text, m->length, offset, TEXT_COLS, &len);
            if (row >= first) {
                draw_cells(TRANSCRIPT_ROW + drawn, 0, ">", lead && user ? 1 : 0, GUTTER, fg, BLACK);
                draw_cells(TRANSCRIPT_ROW + drawn, GUTTER, m->text + offset, len, TEXT_COLS, fg, BLACK);
                drawn++;
            }
            row++; offset = next; lead = false;
        }
        if ((m->partial || m->length == 0) && drawn < TRANSCRIPT_ROWS) {
            const char *mark = m->partial ? "[incomplete]" : "...";
            if (row >= first) {
                draw_cells(TRANSCRIPT_ROW + drawn, 0, "", 0, GUTTER, fg, BLACK);
                draw_cells(TRANSCRIPT_ROW + drawn, GUTTER, mark, strlen(mark), TEXT_COLS, m->partial ? RED : GRAY, BLACK);
                drawn++;
            }
            row++;
        }
    }
    for (; drawn < TRANSCRIPT_ROWS; drawn++) draw_cells(TRANSCRIPT_ROW + drawn, 0, "", 0, COLS, WHITE, BLACK);
    transcript_dirty = false;
    transcript_drawn_ms = plat_millis();
}

/* The composer shows "> ", the tail of the text that fits, and a cursor. */
static void draw_composer(void) {
    const char *text = chat_model_composer_text(&chat);
    size_t len = chat_model_composer_length(&chat), room = COLS * COMPOSER_ROWS - 3;
    char cells[MAX_COLS * COMPOSER_ROWS];
    size_t shown = len > room ? room : len;

    memset(cells, ' ', sizeof(cells));
    cells[0] = '>';
    memcpy(cells + 2, text + (len - shown), shown);
    cells[2 + shown] = '_';
    for (int i = 0; i < COMPOSER_ROWS; i++)
        draw_cells(COMPOSER_ROW + i, 0, cells + i * COLS, COLS, COLS, BLACK, WHITE);
    composer_dirty = false;
}

void chat_mode_redraw(void) {
    sync_with_transport();
    draw_status(true);
    draw_transcript();
    draw_composer();
    draw_rect_spi(0, (COMPOSER_ROW + COMPOSER_ROWS) * ROW_H, LCD_WIDTH - 1, LCD_HEIGHT - 1, WHITE);
}

/* Repaint what changed.  While a reply streams the transcript is repainted
 * at most every STREAM_REDRAW_MS so drawing never starves the network. */
static void refresh(void) {
    if (transcript_dirty && (!chat_model_is_streaming(&chat) ||
            plat_millis() - transcript_drawn_ms >= STREAM_REDRAW_MS))
        draw_transcript();
    if (composer_dirty) draw_composer();
    draw_status(false);
}

static const char *stream_error_text(http_stream_error_t error) {
    switch (error) {
        case HTTP_STREAM_ERROR_NETWORK_DOWN: return "network down";
        case HTTP_STREAM_ERROR_DNS: return "host not found";
        case HTTP_STREAM_ERROR_CONNECT: return "connect failed";
        case HTTP_STREAM_ERROR_CONNECT_TIMEOUT: return "connect timeout";
        case HTTP_STREAM_ERROR_SEND: return "send failed";
        case HTTP_STREAM_ERROR_IDLE_TIMEOUT: return "idle timeout";
        case HTTP_STREAM_ERROR_TIMEOUT: return "request timeout";
        case HTTP_STREAM_ERROR_REMOTE_CLOSED: return "connection closed";
        case HTTP_STREAM_ERROR_PROTOCOL: return "bad HTTP reply";
        case HTTP_STREAM_ERROR_SINK: return "bad reply stream";
        case HTTP_STREAM_ERROR_CANCELLED: return "cancelled";
        case HTTP_STREAM_ERROR_TLS: return "secure connection failed";
        default: return "request failed";
    }
}

static void reply_complete(void) {
    chat_model_complete_response(&chat);
    agent_pending = true;
}

/* Runs inside app_services_poll, possibly while a menu is open or another
 * mode is in front, so it only updates the transcript and flags a repaint. */
static void on_provider_event(void *context, const provider_event_t *event) {
    (void)context;
    if (event == NULL || !chat_model_is_streaming(&chat)) return;
    switch (event->type) {
        case PROVIDER_EVENT_CONTENT:
            if (chat_model_append_response(&chat, event->data, event->length) != 0) {
                app_services_chat_cancel();
                chat_model_fail_response(&chat);
                set_note("reply too long");
            }
            break;
        case PROVIDER_EVENT_DONE:
            reply_complete();
            break;
        case PROVIDER_EVENT_ERROR:
            chat_model_fail_response(&chat);
            snprintf(note, sizeof(note), "%.*s", event->data ? (int)(event->length > NOTE_MAX ? NOTE_MAX : event->length) : 0,
                     event->data ? event->data : "");
            if (!note[0]) set_note("server error");
            break;
    }
    transcript_dirty = true;
}

/* A request that dies in the transport (timeout, refused, link lost) ends
 * without a provider event; settle the transcript from the stream's outcome. */
static void sync_with_transport(void) {
    if (!chat_model_is_streaming(&chat) || app_services_chat_active()) return;
    if (app_services_chat_state() == HTTP_STREAM_DONE) {
        reply_complete();
    } else {
        chat_model_fail_response(&chat);
        if (app_services_chat_error() == HTTP_STREAM_ERROR_HTTP_STATUS) {
            /* What a cloud provider's status means; its error body is never shown. */
            const char *reason = cloud_provider_status_text(config.provider, app_services_chat_status_code());
            if (reason) set_note(reason);
            else snprintf(note, sizeof(note), "HTTP %d", app_services_chat_status_code());
        } else set_note(stream_error_text(app_services_chat_error()));
    }
    transcript_dirty = true;
}

static void cancel_reply(void) {
    if (!chat_model_is_streaming(&chat)) return;
    app_services_chat_cancel();
    chat_model_cancel_response(&chat);
    transcript_dirty = true;
}

static void send(void) {
    static ollama_message_t messages[OLLAMA_MAX_MESSAGES];   /* too big for the stack */
    size_t count;

    if (chat_model_composer_length(&chat) == 0) return;
    if (chat_model_is_streaming(&chat)) { set_note("busy: Esc cancels"); return; }
    if (!config.model[0]) { set_note("set a model (F5)"); return; }
    if (!config.host[0]) { set_note("set host (F5)"); return; }
    if (app_services_wifi_state() != WIFI_STATE_ONLINE) { set_note("Wi-Fi not online"); return; }
    /* A cloud provider is refused here, before anything is sent, until it has
     * a key and the clock has been set over the network (certificates need it). */
    if (ai_config_cloud(&config) != NULL && app_services_cloud_ready() != CLOUD_START_OK) {
        set_note(cloud_provider_start_text(app_services_cloud_ready()));
        return;
    }
    if (app_services_chat_active()) { set_note("busy"); return; }
    if (chat_model_submit(&chat) != 0) { set_note("message too long"); return; }

    /* The array points into the transcript; chat_start serialises it before
     * returning.  The empty in-flight reply is left out by the conversion. */
    count = chat_request_convert(chat_model_message_at(&chat, 0), chat_model_message_count(&chat), NULL,
                                 messages, OLLAMA_MAX_MESSAGES);
    if (count == CHAT_REQUEST_UNMEASURABLE || app_services_chat_start(messages, count, on_provider_event, NULL) != 0) {
        chat_model_fail_response(&chat);
        set_note("could not start");
    } else note[0] = '\0';
    scroll = 0;
    transcript_dirty = composer_dirty = true;
}

/* ---- The agent ----------------------------------------------------------- */

/* If the reply that just finished holds a ```lua block, run it and answer with
 * what it printed, as the next message, up to AGENT_MAX_STEPS times for each
 * message of the user's.  Runs from the key loop, never from a network event. */
static void agent_step(void) {
    static char output[1024], result[AGENT_RESULT_MAX + 1u];
    char error[96];
    const chat_message_t *last;
    const char *code;
    size_t count = chat_model_message_count(&chat), code_length, output_length = 0u;
    script_status_t status;
    bool by_user = false;

    agent_pending = false;
    if (!agent_tools_enabled() || count == 0u) return;
    last = chat_model_message_at(&chat, count - 1u);
    if (last->role != CHAT_ROLE_ASSISTANT || last->partial ||
        !agent_find_script(last->text, last->length, &code, &code_length)) {
        agent_steps = 0;
        return;
    }
    if (agent_steps >= AGENT_MAX_STEPS) {
        set_note("script limit reached");
        agent_steps = 0;
        return;
    }
    agent_steps++;

    set_note("running script (Esc stops)");
    draw_status(true);
    error[0] = '\0';
    status = script_mode_run_agent(code, code_length, AGENT_SCRIPT_TIME_MS, output, sizeof(output),
                                   &output_length, error, sizeof(error), &by_user);
    chat_mode_redraw();   /* an ask() may have drawn a box over the screen */
    if (by_user) {
        /* The person stopped it: nothing is sent back and the loop ends. */
        set_note("script stopped");
        agent_steps = 0;
        transcript_dirty = true;
        return;
    }
    agent_format_result(output, output_length, status == SCRIPT_OK ? NULL : error, result, sizeof(result));
    chat_model_composer_clear(&chat);
    chat_model_composer_append(&chat, result, strlen(result));
    composer_dirty = true;
    note[0] = '\0';
    send();
}

/* ---- Menus --------------------------------------------------------------- */

/* Menus and prompts overlay the chat screen, so each starts from a clean one. */
static int menu(const char *title, const char *const *labels, int count, int sel) {
    chat_mode_redraw();
    return ui_show_list_menu(title, labels, count, sel);
}

static void notice(const char *title, const char *text) {
    menu(title, &text, 1, 0);
}

static void apply_config(void) {
    /* Reconfiguring cancels the request in flight; keep the transcript in step. */
    if (chat_model_is_streaming(&chat)) chat_model_cancel_response(&chat);
    if (app_services_configure(&config) != 0) set_note("settings rejected");
    /* An unsaved configuration still applies for this session. */
    else if (config_store_save(&config, CONFIG_DIR) != AI_CONFIG_OK) set_note("settings not saved");
    else note[0] = '\0';
    transcript_dirty = true;
}

static void explain_rejection(chat_setting_t field, ai_config_status_t status) {
    char text[32];
    long lo = 0, hi = 0;
    switch (field) {
        case CHAT_SETTING_PORT: lo = 1; hi = 65535; break;
        case CHAT_SETTING_CONNECT_TIMEOUT: lo = AI_CONFIG_CONNECT_TIMEOUT_MS_MIN; hi = AI_CONFIG_CONNECT_TIMEOUT_MS_MAX; break;
        case CHAT_SETTING_REQUEST_TIMEOUT: lo = AI_CONFIG_REQUEST_TIMEOUT_MS_MIN; hi = AI_CONFIG_REQUEST_TIMEOUT_MS_MAX; break;
        case CHAT_SETTING_IDLE_TIMEOUT: lo = AI_CONFIG_IDLE_TIMEOUT_MS_MIN; hi = AI_CONFIG_IDLE_TIMEOUT_MS_MAX; break;
        case CHAT_SETTING_MAX_PREDICT: lo = AI_CONFIG_MAX_PREDICT_MIN; hi = AI_CONFIG_MAX_PREDICT_MAX; break;
        case CHAT_SETTING_UTC_OFFSET: lo = AI_CONFIG_UTC_OFFSET_MINUTES_MIN; hi = AI_CONFIG_UTC_OFFSET_MINUTES_MAX; break;
        default: break;
    }
    if (hi) snprintf(text, sizeof(text), " Enter %ld to %ld ", lo, hi);
    else snprintf(text, sizeof(text), "%s", status == AI_CONFIG_VALUE_TOO_LONG ? " Too long " : " Not a valid value ");
    notice(" NOT CHANGED ", text);
}

/* Prompt for one field and store it in target if it validates.  Every field,
 * the Wi-Fi password included, is shown as it is typed, except the API key -
 * which is also the bridge's token - and the typed value is wiped afterwards
 * because it may be a secret. */
static bool edit_setting(ai_config_t *target, chat_setting_t field) {
    char value[UI_INPUT_MAX + 1], title[24];
    unsigned flags = UI_INPUT_ANY_CHAR;
    ai_config_status_t status;

    bool stored_key;

    if (chat_settings_allows_empty(field)) flags |= UI_INPUT_ALLOW_EMPTY;
    /* The Wi-Fi password is typed visibly, so a mistyped one can be seen; the
     * key - or the bridge token, which shares this field - is not. */
    if (field == CHAT_SETTING_API_KEY) flags |= UI_INPUT_MASKED;
    snprintf(title, sizeof(title), " %s ", chat_settings_label(field));
    if (!ui_show_input_dialog(title, value, sizeof(value), flags)) { memset(value, 0, sizeof(value)); return false; }
    status = chat_settings_set(target, field, value);
    stored_key = field == CHAT_SETTING_API_KEY && status == AI_CONFIG_OK && value[0] != '\0';
    memset(value, 0, sizeof(value));
    if (status != AI_CONFIG_OK) { explain_rejection(field, status); return false; }
    /* ai.ini is plain text: anyone holding the card can read the key. */
    if (stored_key) notice(" API KEY ", " Kept unencrypted on SD ");
    return true;
}

static void setting_label(const ai_config_t *from, chat_setting_t field, char *label, size_t capacity) {
    char value[20];
    chat_settings_format(from, field, value, sizeof(value));
    snprintf(label, capacity, " %s: %s ", chat_settings_label(field), value[0] ? value : "(none)");
}

/* Run a network scan to its end, keeping the transport serviced.  The scan is
 * bounded by WIFI_SCAN_TIMEOUT_MS; keys pressed meanwhile are discarded so
 * they cannot pick from the list that follows. */
static bool scan_networks(void) {
    if (app_services_wifi_scan_start() != 0) return false;
    set_note("Scanning...");
    chat_mode_redraw();
    while (app_services_wifi_scan_state() == WIFI_SCAN_SCANNING) {
        app_services_poll();
        lcd_getc(0);
        plat_sleep_ms(20);
    }
    note[0] = '\0';
    return app_services_wifi_scan_state() == WIFI_SCAN_DONE;
}

/* Scan, pick a network into target's SSID, then ask for its password. */
static void scan_and_pick(ai_config_t *target) {
    const char *labels[WIFI_SCAN_MAX_NETWORKS];
    char ssid[WIFI_SCAN_SSID_CAPACITY];
    ai_config_status_t status;
    int count, rssi, sel;

    if (!scan_networks()) { notice(" WI-FI SCAN ", " Scan failed "); return; }
    count = (int)app_services_wifi_scan_count();
    if (count == 0) { notice(" WI-FI SCAN ", " No networks found "); return; }
    for (int i = 0; i < count; i++) {
        app_services_wifi_scan_at((size_t)i, ssid, &rssi);
        snprintf(scan_labels[i], sizeof(scan_labels[i]), " %-21.21s %4d dBm", ssid, rssi);
        labels[i] = scan_labels[i];
    }
    sel = menu(" NETWORKS ", labels, count, 0);
    if (sel < 0 || app_services_wifi_scan_at((size_t)sel, ssid, NULL) != 0) return;
    status = chat_settings_set(target, CHAT_SETTING_SSID, ssid);
    if (status != AI_CONFIG_OK) { explain_rejection(CHAT_SETTING_SSID, status); return; }
    edit_setting(target, CHAT_SETTING_PASSWORD);
}

static void ssid_menu(ai_config_t *target) {
    static const char *const choices[] = {" Scan networks ", " Type manually "};
    int sel = menu(" SSID ", choices, 2, 0);
    if (sel == 0) scan_and_pick(target);
    else if (sel == 1) edit_setting(target, CHAT_SETTING_SSID);
}

/* Choose the provider: Ollama, then the cloud providers.  Changing it also
 * moves the host, port and model to the new provider's own, and drops the API
 * key of a cloud provider being left (see ai_config_set_provider). */
static bool pick_provider(ai_config_t *target) {
    const char *labels[1 + AI_CONFIG_CLOUD_MAX], *names[1 + AI_CONFIG_CLOUD_MAX];
    int count = 1 + (int)ai_config_cloud_count(), current = 0, sel;

    names[0] = AI_CONFIG_PROVIDER_OLLAMA;
    for (int i = 1; i < count; i++) names[i] = ai_config_cloud_at((size_t)i - 1)->name;
    for (int i = 0; i < count; i++) {
        snprintf(choice_labels[i], sizeof(choice_labels[i]), " %s ", names[i]);
        labels[i] = choice_labels[i];
        if (strcmp(target->provider, names[i]) == 0) current = i;
    }
    sel = menu(" PROVIDER ", labels, count, current);
    if (sel < 0 || strcmp(target->provider, names[sel]) == 0) return false;
    return chat_settings_set(target, CHAT_SETTING_PROVIDER, names[sel]) == AI_CONFIG_OK;
}

/* A cloud provider only has the models it lists, so they are picked, not typed. */
static bool pick_cloud_model(ai_config_t *target) {
    const ai_config_cloud_t *cloud = ai_config_cloud(target);
    const char *labels[AI_CONFIG_CLOUD_MODELS_MAX];
    int count = (int)ai_config_cloud_model_count(cloud), current = 0, sel;

    for (int i = 0; i < count; i++) {
        snprintf(choice_labels[i], sizeof(choice_labels[i]), " %s ", cloud->models[i]);
        labels[i] = choice_labels[i];
        if (strcmp(target->model, cloud->models[i]) == 0) current = i;
    }
    sel = menu(" MODEL ", labels, count, current);
    if (sel < 0 || strcmp(target->model, cloud->models[sel]) == 0) return false;
    return chat_settings_set(target, CHAT_SETTING_MODEL, cloud->models[sel]) == AI_CONFIG_OK;
}

static bool is_wifi_setting(int field) {
    return field == CHAT_SETTING_SSID || field == CHAT_SETTING_PASSWORD;
}

/* Wi-Fi has its own dialog: the network is not part of the AI provider. */
static void wifi_menu(void) {
    const char *labels[3];
    int sel = 0;

    draft = config;
    while (1) {
        setting_label(&draft, CHAT_SETTING_SSID, setting_labels[0], sizeof(setting_labels[0]));
        setting_label(&draft, CHAT_SETTING_PASSWORD, setting_labels[1], sizeof(setting_labels[1]));
        labels[0] = setting_labels[0];
        labels[1] = setting_labels[1];
        labels[2] = " Apply & connect ";
        sel = menu(" WI-FI SETTINGS ", labels, 3, sel);
        if (sel < 0) break;
        if (sel == 2) { config = draft; apply_config(); break; }
        if (sel == 0) ssid_menu(&draft);
        else edit_setting(&draft, CHAT_SETTING_PASSWORD);
    }
    memset(&draft, 0, sizeof(draft));
}

static void settings_menu(void) {
    const char *labels[CHAT_SETTING_COUNT];
    chat_setting_t fields[CHAT_SETTING_COUNT];
    int count = 0, sel = 0;

    draft = config;
    while (1) {
        count = 0;
        for (int i = 0; i < CHAT_SETTING_COUNT; i++) {
            if (is_wifi_setting(i)) continue;
            fields[count] = (chat_setting_t)i;
            setting_label(&draft, fields[count], setting_labels[count], sizeof(setting_labels[count]));
            labels[count] = setting_labels[count];
            count++;
        }
        labels[count] = " Apply & connect ";
        sel = menu(" CHAT SETTINGS ", labels, count + 1, sel);
        if (sel < 0) break;
        if (sel == count) { config = draft; apply_config(); break; }
        if (fields[sel] == CHAT_SETTING_PROVIDER) pick_provider(&draft);
        else if (fields[sel] == CHAT_SETTING_MODEL && ai_config_cloud(&draft) != NULL) pick_cloud_model(&draft);
        else edit_setting(&draft, fields[sel]);
    }
    memset(&draft, 0, sizeof(draft));
}

static void make_auto_title(const char *src, size_t src_len, char *dst, size_t dst_cap) {
    size_t out = 0u;
    bool in_space = false;
    size_t i = 0u;

    while (i < src_len && ((unsigned char)src[i] <= ' ' || src[i] == '\t' || src[i] == '\n' || src[i] == '\r')) {
        i++;
    }
    for (; i < src_len && out + 1u < dst_cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c <= ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!in_space && out > 0u && out + 1u < dst_cap) {
                dst[out++] = ' ';
                in_space = true;
            }
        } else {
            dst[out++] = (char)c;
            in_space = false;
        }
    }
    while (out > 0u && dst[out - 1u] == ' ') {
        out--;
    }
    dst[out] = '\0';
    if (out == 0u) {
        snprintf(dst, dst_cap, "chat");
    }
}

/* The title a chat is saved and exported under: its first user message. */
static void current_title(char *title, size_t capacity) {
    size_t count = chat_model_message_count(&chat);
    const chat_message_t *first_user = NULL;
    for (size_t i = 0u; i < count; i++) {
        const chat_message_t *m = chat_model_message_at(&chat, i);
        if (m != NULL && m->role == CHAT_ROLE_USER) {
            first_user = m;
            break;
        }
    }
    if (first_user != NULL && first_user->length > 0u) {
        make_auto_title(first_user->text, first_user->length, title, capacity);
    } else {
        snprintf(title, capacity, "chat");
    }
}

static void save_chat_action(void) {
    if (chat_model_is_streaming(&chat)) {
        set_note("busy: Esc cancels");
        return;
    }
    if (chat_model_message_count(&chat) == 0u) {
        set_note("nothing to save");
        return;
    }
    char auto_title[CONV_STORE_TITLE_MAX + 1u];
    current_title(auto_title, sizeof(auto_title));
    conv_store_status_t st = conv_store_save(&chat, auto_title, CONFIG_DIR);
    if (st == CONV_STORE_OK) {
        set_note("saved");
    } else {
        set_note("save failed");
    }
}

static void export_chat_action(void) {
    if (chat_model_is_streaming(&chat)) {
        set_note("busy: Esc cancels");
        return;
    }
    if (chat_model_message_count(&chat) == 0u) {
        set_note("nothing to export");
        return;
    }
    char auto_title[CONV_STORE_TITLE_MAX + 1u];
    char path[CONV_STORE_PATH_CAPACITY];
    current_title(auto_title, sizeof(auto_title));
    if (conv_store_export_path(auto_title, CONFIG_DIR, path, sizeof(path)) == CONV_STORE_OK &&
        conv_store_export(&chat, auto_title, path, NULL) == CONV_STORE_OK) {
        /* Name the file (as much of it as the status line holds) so it can be found. */
        snprintf(note, sizeof(note), "wrote %s", path + sizeof(CONFIG_DIR));
    } else {
        set_note("export failed");
    }
}

static void open_chat_action(void) {
    size_t count = 0u;
    conv_store_status_t st = conv_store_list(CONFIG_DIR, conv_titles, &count, CONV_STORE_MAX_CONVERSATIONS);
    if (st != CONV_STORE_OK || count == 0u) {
        set_note("no saved chats");
        return;
    }
    for (size_t i = 0u; i < count; i++) {
        snprintf(conv_labels[i], sizeof(conv_labels[i]), " %s ", conv_titles[i]);
        conv_label_ptrs[i] = conv_labels[i];
    }
    int sel = menu(" SAVED CHATS ", conv_label_ptrs, (int)count, 0);
    if (sel < 0 || (size_t)sel >= count) {
        return;
    }
    cancel_reply();
    if (conv_store_load(&chat, conv_titles[sel], CONFIG_DIR) == CONV_STORE_OK) {
        scroll = 0u;
        note[0] = '\0';
        transcript_dirty = composer_dirty = true;
    } else {
        set_note("load failed");
    }
}

static void delete_chat_action(void) {
    size_t count = 0u;
    conv_store_status_t st = conv_store_list(CONFIG_DIR, conv_titles, &count, CONV_STORE_MAX_CONVERSATIONS);
    if (st != CONV_STORE_OK || count == 0u) {
        set_note("no saved chats");
        return;
    }
    for (size_t i = 0u; i < count; i++) {
        snprintf(conv_labels[i], sizeof(conv_labels[i]), " %s ", conv_titles[i]);
        conv_label_ptrs[i] = conv_labels[i];
    }
    int sel = menu(" DELETE CHAT ", conv_label_ptrs, (int)count, 0);
    if (sel < 0 || (size_t)sel >= count) {
        return;
    }
    if (conv_store_delete(conv_titles[sel], CONFIG_DIR) == CONV_STORE_OK) {
        set_note("deleted");
    } else {
        set_note("delete failed");
    }
}

static bool conversations_menu(void) {
    static const char *const choices[] = {" Save chat ", " Open saved ", " Delete saved ", " Export to SD "};
    int sel = menu(" CONVERSATIONS ", choices, 4, 0);
    if (sel < 0) {
        return false;
    }
    if (sel == 0) {
        save_chat_action();
    } else if (sel == 1) {
        open_chat_action();
    } else if (sel == 2) {
        delete_chat_action();
    } else if (sel == 3) {
        export_chat_action();
    }
    return true;
}

static void chat_menu(void) {
    const char *labels[6];
    char tools_label[24];
    int sel = 0;

    while (1) {
        setting_label(&config, CHAT_SETTING_MODEL, setting_labels[0], sizeof(setting_labels[0]));
        setting_label(&config, CHAT_SETTING_PROVIDER, setting_labels[1], sizeof(setting_labels[1]));
        labels[0] = setting_labels[0]; labels[1] = setting_labels[1];
        labels[2] = " Connection settings ";
        labels[3] = " Conversations ";
        labels[4] = " New chat ";
        snprintf(tools_label, sizeof(tools_label), " Device tools: %s ", agent_tools_enabled() ? "on" : "off");
        labels[5] = tools_label;
        sel = menu(" CHAT ", labels, 6, sel);
        if (sel == 0) {
            if (ai_config_cloud(&config) != NULL ? pick_cloud_model(&config) : edit_setting(&config, CHAT_SETTING_MODEL))
                apply_config();
        }
        else if (sel == 1) { if (pick_provider(&config)) apply_config(); }
        else if (sel == 2) settings_menu();
        else if (sel == 3) { if (conversations_menu()) break; }
        else if (sel == 5) agent_tools_set_enabled(!agent_tools_enabled());
        else if (sel == 4) { cancel_reply(); chat_model_reset(&chat); agent_steps = 0; agent_pending = false; note[0] = '\0'; scroll = 0; break; }
        else break;
    }
    chat_mode_redraw();
}

/* ---- Entry points -------------------------------------------------------- */

void chat_mode_reload_settings(void) {
    if (config_store_load(&config, CONFIG_DIR) != AI_CONFIG_OK) {
        set_note("ai.ini unreadable");
        return;
    }
    /* The card may have been edited while it was the computer's: the services
     * take the settings from the file as they would at boot. */
    if (config.ssid[0]) app_services_configure(&config);
    chat_request_measure_init(&measure, &config, app_services_scratch_provider());
    set_note("settings reloaded");
}

void chat_mode_init(void) {
    ai_config_status_t loaded;

    memset(&chat, 0, sizeof(chat));
    ai_config_init(&config);
    loaded = config_store_load(&config, CONFIG_DIR);
    chat_request_measure_init(&measure, &config, app_services_scratch_provider());
    chat_model_init(&chat, chat_request_measure, &measure, OLLAMA_REQUEST_MAX);
    note[0] = '\0'; status_drawn[0] = '\0';
    /* Saved credentials rejoin Wi-Fi at boot; a bad file leaves the defaults. */
    if (loaded != AI_CONFIG_OK) set_note("ai.ini unreadable");
    else if (config.ssid[0]) app_services_configure(&config);
    scroll = 0;
    agent_tools_set_enabled(true);
    transcript_dirty = composer_dirty = false;
}

void chat_mode_show_connection_settings(void) { settings_menu(); }
void chat_mode_show_wifi_settings(void) { wifi_menu(); }

void chat_mode_handle_input(int c) {
    sync_with_transport();
    if (agent_pending) agent_step();
    switch (c) {
        case KEY_F5: chat_menu(); return;
        case KEY_ENTER: agent_steps = 0; send(); break;
        case KEY_ESC:
            if (chat_model_is_streaming(&chat)) { cancel_reply(); set_note("cancelled"); }
            else { chat_model_composer_clear(&chat); composer_dirty = true; }
            break;
        case KEY_BACKSPACE:
            if (chat_model_composer_backspace(&chat) == 0) composer_dirty = true;
            break;
        case KEY_UP: scroll += SCROLL_STEP; transcript_dirty = true; break;
        case KEY_DOWN: scroll = scroll > SCROLL_STEP ? scroll - SCROLL_STEP : 0; transcript_dirty = true; break;
        default:
            if (c >= 32 && c < 127) {
                char ch = (char)c;
                if (chat_model_composer_append(&chat, &ch, 1) == 0) composer_dirty = true;
            }
    }
    refresh();
}
