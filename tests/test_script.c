#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "script/script.h"
#include "test_util.h"

static char out[4096];
static int beeps, errors, polls, abort_after;
static const char *answer;

static void host_print(void *ctx, const char *text) { (void)ctx; strncat(out, text, sizeof(out) - strlen(out) - 1); }
static bool host_aborted(void *ctx) { (void)ctx; return abort_after > 0 && ++polls > abort_after; }
static void host_sleep(void *ctx, unsigned ms) { (void)ctx; (void)ms; }
static unsigned host_millis(void *ctx) { (void)ctx; return 1234u; }
static void host_sound(void *ctx, int kind) { (void)ctx; if (kind == 0) beeps++; else errors++; }
static bool host_ask(void *ctx, const char *prompt, char *text, size_t capacity) {
    (void)ctx; (void)prompt;
    if (answer == NULL) return false;
    snprintf(text, capacity, "%s", answer);
    return true;
}

static script_status_t run(const char *root, const char *source, char *message, size_t capacity) {
    script_host_t host = {NULL, root, host_print, host_aborted, host_sleep, host_millis, host_sound, host_ask};
    out[0] = '\0';
    return script_run(&host, source, strlen(source), "test", message, capacity);
}

static void write_file(const char *dir, const char *name, const char *text) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}

#define EVAL(text) script_session_eval(s, (text), strlen(text), message, sizeof(message), &incomplete)

/* A session keeps its state between lines, like a REPL. */
static void check_session(const char *dir) {
    script_host_t host = {NULL, dir, host_print, host_aborted, host_sleep, host_millis, host_sound, host_ask};
    char message[200];
    bool incomplete;
    script_session_t *s = script_session_open(&host, message, sizeof(message));

    CHECK(s != NULL);
    if (s == NULL) return;
    /* A second session cannot be opened beside the first. */
    CHECK(script_session_open(&host, message, sizeof(message)) == NULL);

    out[0] = '\0';
    CHECK(EVAL("x = 21") == SCRIPT_OK);
    CHECK_STR_EQ(out, "");                                  /* a statement prints nothing */
    CHECK(EVAL("x * 2") == SCRIPT_OK);
    CHECK_STR_EQ(out, "42\n");                              /* an expression shows its value */
    out[0] = '\0';
    CHECK(EVAL("1, 'two', nil") == SCRIPT_OK);
    CHECK_STR_EQ(out, "1\ttwo\tnil\n");
    out[0] = '\0';
    CHECK(EVAL("function sq(n) return n * n end") == SCRIPT_OK);
    CHECK(EVAL("sq(x)") == SCRIPT_OK);
    CHECK_STR_EQ(out, "441\n");
    out[0] = '\0';
    CHECK(EVAL("print('hi')") == SCRIPT_OK);
    CHECK_STR_EQ(out, "hi\n");                              /* print once, not also as a value */

    /* A line that is not yet a whole statement asks for more. */
    CHECK(EVAL("for i = 1, 3 do") == SCRIPT_ERROR);
    CHECK(incomplete);
    out[0] = '\0';
    CHECK(EVAL("for i = 1, 3 do\nprint(i)\nend") == SCRIPT_OK);
    CHECK(!incomplete);
    CHECK_STR_EQ(out, "1\n2\n3\n");

    /* Errors are reported and the session carries on. */
    CHECK(EVAL("x = = 1") == SCRIPT_ERROR);
    CHECK(!incomplete && strstr(message, "repl:1") != NULL);
    CHECK(EVAL("error('boom')") == SCRIPT_ERROR);
    CHECK(strstr(message, "boom") != NULL);
    out[0] = '\0';
    CHECK(EVAL("x") == SCRIPT_OK);
    CHECK_STR_EQ(out, "21\n");

    /* A script run in the session sees and leaves its globals. */
    CHECK(script_session_run(s, "y = x + 1", strlen("y = x + 1"), "snippet", message, sizeof(message)) == SCRIPT_OK);
    out[0] = '\0';
    CHECK(EVAL("y") == SCRIPT_OK);
    CHECK_STR_EQ(out, "22\n");

    /* load() builds an eval loop from text, and refuses binary chunks. */
    out[0] = '\0';
    CHECK(EVAL("load('return 6 * 7')()") == SCRIPT_OK);
    CHECK_STR_EQ(out, "42\n");
    out[0] = '\0';
    CHECK(EVAL("load('return +')") == SCRIPT_OK);
    CHECK(strncmp(out, "nil\t", 4) == 0);
    out[0] = '\0';
    CHECK(EVAL("load('\\27Lua')") == SCRIPT_OK);
    CHECK(strncmp(out, "nil\t", 4) == 0);

    /* A runaway line is stopped and the session survives it. */
    abort_after = 3; polls = 0;
    CHECK(EVAL("while true do end") == SCRIPT_ABORTED);
    abort_after = 0;
    out[0] = '\0';
    CHECK(EVAL("x") == SCRIPT_OK);
    CHECK_STR_EQ(out, "21\n");

    script_session_close(s);
    /* ... and a new one starts from nothing. */
    s = script_session_open(&host, message, sizeof(message));
    CHECK(s != NULL);
    out[0] = '\0';
    CHECK(EVAL("x") == SCRIPT_OK);
    CHECK_STR_EQ(out, "nil\n");
    script_session_close(s);
}

void test_script(void) {
    char dir[] = "/tmp/coyote_script_XXXXXX", message[256];
    script_status_t status;

    CHECK(mkdtemp(dir) != NULL);

    /* Basics: language, print, host helpers. */
    CHECK(run(dir, "print(1+2, 'x', nil)", message, sizeof(message)) == SCRIPT_OK);
    CHECK_STR_EQ(out, "3\tx\tnil\n");
    CHECK(run(dir, "print(millis()) sound.beep() sound.error() sound.beep()", message, sizeof(message)) == SCRIPT_OK);
    CHECK_STR_EQ(out, "1234\n");
    CHECK(beeps == 2 && errors == 1);
    answer = "bob";
    run(dir, "print(ask('name?'))", message, sizeof(message));
    CHECK_STR_EQ(out, "bob\n");
    answer = NULL;
    run(dir, "print(ask('name?'))", message, sizeof(message));
    CHECK_STR_EQ(out, "nil\n");
    run(dir, "local t = {} for i=1,5 do t[#t+1] = i*i end print(table.concat(t, ','), ('abc'):upper(), math.floor(2.7))", message, sizeof(message));
    CHECK_STR_EQ(out, "1,4,9,16,25\tABC\t2\n");

    /* Errors carry the message and line. */
    status = run(dir, "print('a')\nerror('boom')", message, sizeof(message));
    CHECK(status == SCRIPT_ERROR);
    CHECK(strstr(message, "boom") != NULL && strstr(message, ":2:") != NULL);
    status = run(dir, "x = = 1", message, sizeof(message));
    CHECK(status == SCRIPT_ERROR && strstr(message, "test:1") != NULL);

    /* Only the safe libraries are there. */
    run(dir, "print(io, os, package, debug, loadfile, require, collectgarbage)", message, sizeof(message));
    CHECK_STR_EQ(out, "nil\tnil\tnil\tnil\tnil\tnil\tnil\n");

    /* Files: write, read, append, list, delete, in the root. */
    run(dir, "print(fs.write('a.txt', 'hello'))", message, sizeof(message));
    CHECK_STR_EQ(out, "true\n");
    run(dir, "fs.append('a.txt', ' world') print(fs.read('a.txt'), fs.exists('a.txt'), fs.exists('nope'))", message, sizeof(message));
    CHECK_STR_EQ(out, "hello world\ttrue\tfalse\n");
    run(dir, "print(fs.read('nope'))", message, sizeof(message));
    CHECK_STR_EQ(out, "nil\tcannot open\n");
    run(dir, "local n = fs.list() print(#n, n[1])", message, sizeof(message));
    CHECK_STR_EQ(out, "1\ta.txt\n");
    run(dir, "print(fs.delete('a.txt'), fs.exists('a.txt'))", message, sizeof(message));
    CHECK_STR_EQ(out, "true\tfalse\n");

    /* The sandbox: no escaping the root, no settings, no store scratch files. */
    write_file(dir, "ai.ini", "password=secret\n");
    write_file(dir, "bluetooth.ini", "x\n");
    write_file(dir, "x.bak", "x\n");
    run(dir, "print(fs.read('ai.ini')) print(fs.read('AI.INI')) print(fs.write('ai.ini', 'x'))"
             "print(fs.read('../etc/passwd')) print(fs.read('/etc/passwd')) print(fs.read('a/../../b'))"
             "print(fs.delete('bluetooth.ini')) print(fs.read('x.bak'))", message, sizeof(message));
    CHECK(strstr(out, "secret") == NULL);
    CHECK(strstr(out, "path not allowed") != NULL);
    CHECK(strstr(out, "cannot open") == NULL);
    {
        char path[256];
        snprintf(path, sizeof(path), "%s/ai.ini", dir);
        FILE *f = fopen(path, "r");
        CHECK(f != NULL);
        if (f) fclose(f);
    }
    run(dir, "local n = fs.list() local seen = {} for _, v in ipairs(n) do seen[#seen+1] = v end print(#seen)", message, sizeof(message));
    CHECK_STR_EQ(out, "0\n");                      /* the protected files are not even listed */
    CHECK(script_path_allowed("notes/a.lua"));
    CHECK(!script_path_allowed("notes/../a.lua"));
    CHECK(!script_path_allowed(""));
    CHECK(!script_path_allowed("a:b"));

    /* Saved functions: dofile, and init.lua before every script. */
    write_file(dir, "lib.lua", "function double(n) return n * 2 end return 'loaded'");
    run(dir, "print(dofile('lib.lua')) print(double(21))", message, sizeof(message));
    CHECK_STR_EQ(out, "loaded\n42\n");
    write_file(dir, "init.lua", "function greet(n) return 'hi ' .. n end");
    run(dir, "print(greet('you'))", message, sizeof(message));
    CHECK_STR_EQ(out, "hi you\n");
    write_file(dir, "init.lua", "error('bad init')");
    CHECK(run(dir, "print('never')", message, sizeof(message)) == SCRIPT_ERROR);
    CHECK(strstr(message, "bad init") != NULL && strstr(out, "never") == NULL);
    remove((snprintf(message, sizeof(message), "%s/init.lua", dir), message));

    /* A runaway script can be stopped; memory is capped. */
    abort_after = 3; polls = 0;
    CHECK(run(dir, "while true do end", message, sizeof(message)) == SCRIPT_ABORTED);
    abort_after = 0;
    CHECK(run(dir, "local s = 'x' while true do s = s .. s end", message, sizeof(message)) == SCRIPT_ERROR);
    CHECK(strstr(message, "memory") != NULL);
    abort_after = 2; polls = 0;
    CHECK(run(dir, "for i = 1, 100 do sleep(10) end", message, sizeof(message)) == SCRIPT_ABORTED);
    abort_after = 0;
    abort_after = 2; polls = 0;
    CHECK(run(dir, "sleep(1000000000)", message, sizeof(message)) == SCRIPT_ABORTED);   /* a very long sleep */
    abort_after = 0;

    /* Runaway recursion and absurd nesting end in errors, not crashes. */
    CHECK(run(dir, "function f(n) return 1 + f(n + 1) end f(1)", message, sizeof(message)) == SCRIPT_ERROR);
    {
        char deep[512] = "x = ";
        for (int i = 0; i < 100; i++) strcat(deep, "(");
        strcat(deep, "1");
        for (int i = 0; i < 100; i++) strcat(deep, ")");
        CHECK(run(dir, deep, message, sizeof(message)) == SCRIPT_ERROR);
    }

    check_session(dir);

    /* Binary chunks are refused. */
    CHECK(run(dir, "print(('\\27Lua'))", message, sizeof(message)) == SCRIPT_OK);
    {
        char path[256];
        write_file(dir, "bin.lua", "\27Lua binary");
        snprintf(path, sizeof(path), "%s", "dofile('bin.lua')");
        CHECK(run(dir, path, message, sizeof(message)) == SCRIPT_ERROR);
    }
}
