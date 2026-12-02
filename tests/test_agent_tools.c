#define _DEFAULT_SOURCE
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "agent/agent_tools.h"
#include "script/script_capture.h"
#include "test_util.h"

static bool find(const char *reply, const char *expect) {
    const char *code;
    size_t length;
    bool found = agent_find_script(reply, strlen(reply), &code, &length);

    if (expect == NULL) return !found;
    return found && length == strlen(expect) && memcmp(code, expect, length) == 0;
}

static unsigned now_ms;
static int aborted_polls, abort_after;
static int beeps;
static const char *answer;      /* what the "person" types; NULL: they press Esc */
static unsigned answer_takes_ms;
static char last_question[64];

static unsigned t_millis(void *ctx) { (void)ctx; return now_ms; }
static void t_sleep(void *ctx, unsigned ms) { (void)ctx; now_ms += ms; }
static void t_sound(void *ctx, int kind) { (void)ctx; (void)kind; beeps++; }
static bool t_ask(void *ctx, const char *prompt, char *text, size_t capacity) {
    (void)ctx;
    snprintf(last_question, sizeof(last_question), "%s", prompt);
    now_ms += answer_takes_ms;
    if (answer == NULL) return false;
    snprintf(text, capacity, "%s", answer);
    return true;
}
static bool t_aborted(void *ctx) { (void)ctx; return abort_after > 0 && ++aborted_polls > abort_after; }

#define CAPTURE(limit, src, out, cap) \
    script_capture(&base, (limit), (src), strlen(src), "agent", (out), (cap), &length, message, sizeof(message), &by_user)

void test_agent_tools(void) {
    char dir[] = "/tmp/coyote_agent_XXXXXX", out[256], message[200], result[AGENT_RESULT_MAX + 1u];
    const script_host_t base = {NULL, dir, NULL, t_aborted, t_sleep, t_millis, t_sound, t_ask};
    script_status_t status;
    size_t length;
    bool by_user;

    /* Finding the script in a reply. */
    CHECK(find("Sure.\n```lua\nprint(1)\n```", "print(1)\n"));
    CHECK(find("```lua\nprint(1)\n```\ntrailing words", "print(1)\n"));
    CHECK(find("```Lua\nx=1\n```", "x=1\n"));
    CHECK(find("```lua \r\nx=1\n```", "x=1\n"));
    CHECK(find("text ```lua\nx=1\n```", "x=1\n"));
    CHECK(find("```\nplain\n```\nthen\n```lua\nx=2\n```", "x=2\n"));   /* skips a block that is not Lua */
    CHECK(find("```lua\na\n``` and ```lua\nb\n```", "a\n"));          /* the first one */
    CHECK(find("No code here.", NULL));
    CHECK(find("```lua\nprint(1)", NULL));                              /* never closed: the reply was cut */
    CHECK(find("```lua\n\n  \n```", NULL));                             /* empty */
    CHECK(find("```python\nprint(1)\n```", NULL));
    CHECK(find("```lua", NULL));
    CHECK(find("", NULL));

    /* The system prompt: untouched while off, extended while on. */
    agent_tools_set_enabled(false);
    CHECK_STR_EQ(agent_system_prompt("be brief"), "be brief");
    CHECK(agent_system_prompt(NULL) == NULL);
    agent_tools_set_enabled(true);
    CHECK(agent_tools_enabled());
    CHECK(strncmp(agent_system_prompt("be brief"), "be brief To act on the device", 29) == 0);
    CHECK(strstr(agent_system_prompt("be brief"), "```lua") != NULL);
    CHECK(strncmp(agent_system_prompt(""), "To act on the device", 20) == 0);
    CHECK(strncmp(agent_system_prompt(NULL), "To act on the device", 20) == 0);
    CHECK(strlen(agent_system_prompt("x")) < 600);              /* the request has 2 KB for everything */
    agent_tools_set_enabled(false);

    /* Results. */
    length = agent_format_result("42\n", 3, NULL, result, sizeof(result));
    CHECK_STR_EQ(result, "Output:\n42");
    CHECK(length == strlen(result));
    agent_format_result("", 0, NULL, result, sizeof(result));
    CHECK_STR_EQ(result, "Output: (none)");
    agent_format_result("", 0, "test:1: boom", result, sizeof(result));
    CHECK_STR_EQ(result, "Error: test:1: boom");
    agent_format_result("partial\n", 8, "test:3: boom", result, sizeof(result));
    CHECK_STR_EQ(result, "Error: test:3: boom\nOutput:\npartial");
    {
        char big[2000];
        memset(big, 'x', sizeof(big));
        length = agent_format_result(big, sizeof(big), NULL, result, sizeof(result));
        CHECK(length == AGENT_RESULT_MAX || length == sizeof(result) - 1u);
        CHECK(length < sizeof(result) && strlen(result) == length);
        CHECK(strcmp(result + length - 5, "[cut]") == 0);
    }
    CHECK(agent_format_result("x", 1, NULL, result, 0) == 0);

    /* Capturing a script's output, with the sandbox of any script. */
    CHECK(mkdtemp(dir) != NULL);
    status = CAPTURE(5000, "print('hi') print(1+1) sound.beep()", out, sizeof(out));
    CHECK(status == SCRIPT_OK);
    CHECK_STR_EQ(out, "hi\n2\n");
    CHECK(length == 5 && beeps == 1 && !by_user);

    status = CAPTURE(5000, "fs.write('a.txt','x') print(fs.read('a.txt'), fs.read('ai.ini'))", out, sizeof(out));
    CHECK(status == SCRIPT_OK);
    CHECK(strstr(out, "x\tnil\tpath not allowed") != NULL);

    /* ask() reaches the person at the device, and their answer goes back. */
    answer = "Ada";
    status = CAPTURE(5000, "print('hi ' .. ask('who?'))", out, sizeof(out));
    CHECK(status == SCRIPT_OK && strcmp(out, "hi Ada\n") == 0);
    CHECK_STR_EQ(last_question, "who?");
    /* Esc at the prompt is nil. */
    answer = NULL;
    status = CAPTURE(5000, "print(ask('who?'))", out, sizeof(out));
    CHECK(status == SCRIPT_OK && strcmp(out, "nil\n") == 0);
    /* The time spent answering is not the script's: a minute at the prompt
     * does not trip a five-second limit, but five seconds of its own would. */
    answer = "x";
    answer_takes_ms = 60000u;
    now_ms = 0u;
    status = CAPTURE(5000, "print(ask('slow?')) print(ask('again?'))", out, sizeof(out));
    CHECK(status == SCRIPT_OK && strcmp(out, "x\nx\n") == 0);
    answer_takes_ms = 0u;
    now_ms = 0u;
    status = CAPTURE(2000, "ask('x') while true do sleep(100) end", out, sizeof(out));
    CHECK(status == SCRIPT_ABORTED && strcmp(message, "stopped: time limit") == 0);
    answer = NULL;

    status = CAPTURE(5000, "print('before') error('bad')", out, sizeof(out));
    CHECK(status == SCRIPT_ERROR && strstr(message, "bad") != NULL && strcmp(out, "before\n") == 0);

    /* Output is capped, not overrun. */
    status = CAPTURE(5000, "for i=1,200 do print('0123456789') end", out, 64);
    CHECK(status == SCRIPT_OK && length == 63 && strlen(out) == 63);

    /* A script that will not stop is stopped by the time limit. */
    now_ms = 1000;
    status = CAPTURE(2000, "while true do sleep(100) end", out, sizeof(out));
    CHECK(status == SCRIPT_ABORTED && !by_user);
    CHECK_STR_EQ(message, "stopped: time limit");
    CHECK(now_ms >= 3000 && now_ms < 3500);

    /* And by a person pressing Esc. */
    abort_after = 3; aborted_polls = 0; now_ms = 0;
    status = CAPTURE(60000, "while true do sleep(10) end", out, sizeof(out));
    CHECK(status == SCRIPT_ABORTED && by_user);
    abort_after = 0;
}
