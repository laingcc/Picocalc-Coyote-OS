#include "agent/agent_tools.h"

#include <stdio.h>
#include <string.h>

#define PROMPT_CAPACITY 768u

static bool enabled;
static char prompt[PROMPT_CAPACITY];

static const char TOOLS_PROMPT[] =
    "To act on the device, reply with one ```lua block and nothing after it; the device runs it "
    "and sends back what it printed. Lua API: print(), fs.list([dir]), fs.read(path), "
    "fs.write(path,text), fs.append(path,text), fs.delete(path), fs.exists(path) (files are in "
    "/coyote, up to 16KB), ask(question) (asks the user; under 20 characters; nil if they cancel), "
    "sound.beep(), sleep(ms), millis(). Keep scripts short and output small. "
    "A reply without a ```lua block is your final answer.";

bool agent_tools_enabled(void) { return enabled; }
void agent_tools_set_enabled(bool value) { enabled = value; }

const char *agent_system_prompt(const char *user_prompt) {
    int n;

    if (!enabled) return user_prompt;
    if (user_prompt == NULL) user_prompt = "";
    n = snprintf(prompt, sizeof(prompt), "%s%s%s", user_prompt, user_prompt[0] ? " " : "", TOOLS_PROMPT);
    if (n < 0 || (size_t)n >= sizeof(prompt)) return user_prompt;   /* cannot happen with a 128-byte prompt */
    return prompt;
}

static bool is_lua_tag(const char *tag, size_t length) {
    static const char lua[] = "lua";

    if (length != 3u) return false;
    for (size_t i = 0u; i < 3u; i++) {
        char c = tag[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != lua[i]) return false;
    }
    return true;
}

bool agent_find_script(const char *reply, size_t length, const char **code, size_t *code_length) {
    size_t i = 0u;

    while (i + 3u <= length) {
        size_t tag_start, tag_end, body, close;

        if (memcmp(&reply[i], "```", 3) != 0) { i++; continue; }
        tag_start = i + 3u;
        tag_end = tag_start;
        while (tag_end < length && reply[tag_end] != '\n') tag_end++;
        if (tag_end >= length) return false;
        /* Trailing spaces or a carriage return after the tag are allowed. */
        {
            size_t end = tag_end;
            while (end > tag_start && (reply[end - 1u] == ' ' || reply[end - 1u] == '\r')) end--;
            if (!is_lua_tag(&reply[tag_start], end - tag_start)) {
                /* Some other block: skip to its end so its closing fence is not taken for an opening one. */
                size_t j = tag_end + 1u;
                while (j + 3u <= length && memcmp(&reply[j], "```", 3) != 0) j++;
                i = j + 3u;
                continue;
            }
        }
        body = tag_end + 1u;
        close = body;
        while (close + 3u <= length && memcmp(&reply[close], "```", 3) != 0) close++;
        if (close + 3u > length) return false;   /* not closed */
        for (size_t k = body; k < close; k++) {
            if (reply[k] != ' ' && reply[k] != '\t' && reply[k] != '\n' && reply[k] != '\r') {
                *code = &reply[body];
                *code_length = close - body;
                return true;
            }
        }
        return false;   /* empty */
    }
    return false;
}

typedef struct { char *out; size_t capacity, length; bool cut; } sink_t;

static void put(sink_t *sink, const char *text, size_t length) {
    size_t room = sink->capacity - 1u - sink->length;

    if (length > room) { length = room; sink->cut = true; }
    memcpy(sink->out + sink->length, text, length);
    sink->length += length;
}

size_t agent_format_result(const char *output, size_t output_length, const char *error,
                           char *out, size_t capacity) {
    static const char marker[] = "[cut]";
    sink_t sink = {out, capacity, 0u, false};
    bool has_error = error != NULL && error[0] != '\0';

    if (capacity == 0u) return 0u;
    if (has_error) {
        put(&sink, "Error: ", 7u);
        put(&sink, error, strlen(error));
        if (output_length > 0u) put(&sink, "\nOutput:\n", 9u);
    } else if (output_length > 0u) {
        put(&sink, "Output:\n", 8u);
    } else {
        put(&sink, "Output: (none)", 14u);
    }
    put(&sink, output, output_length);
    /* Trailing newlines add nothing. */
    while (!sink.cut && sink.length > 0u && out[sink.length - 1u] == '\n') sink.length--;
    /* Say so when the end was dropped, over the last characters kept. */
    if (sink.cut && sink.length >= sizeof(marker) - 1u)
        memcpy(out + sink.length - (sizeof(marker) - 1u), marker, sizeof(marker) - 1u);
    out[sink.length] = '\0';
    return sink.length;
}
