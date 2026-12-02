#ifndef COYOTE_SCRIPT_H
#define COYOTE_SCRIPT_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Lua scripting.  A script gets only what is wired up here: print, a few
 * helpers, and fs.* confined to one directory.  There is no io, os, package or
 * debug library, no load, and no way to reach the settings file, so a script,
 * and later the agent that writes one, can work with the user's files without
 * being able to read the Wi-Fi password or an API key.
 *
 * What a script sees, besides standard Lua (base, string, table, math, utf8,
 * coroutine):
 *
 *   print(...)            show text
 *   ask(prompt)           ask the user for a line; nil if cancelled
 *   sleep(ms)             wait; Esc stops the script
 *   millis()              milliseconds since boot
 *   sound.beep()  sound.error()
 *   fs.list([dir])        table of names           fs.exists(path)
 *   fs.read(path)         string, or nil, message  fs.delete(path)
 *   fs.write(path, text)  true, or nil, message    fs.append(path, text)
 *   dofile(path)          run another saved script, so saved functions can be shared
 *
 * Paths are relative to the root directory ("/coyote" on the device) and may
 * not climb out of it.  Before a script runs, <root>/init.lua is run too if it
 * exists: put functions there to have them in every script.
 */

#define SCRIPT_MEMORY_LIMIT (64u * 1024u)   /* Lua's heap, in bytes */
#define SCRIPT_FILE_MAX 16384u              /* most fs.read/write/append handle */

typedef enum { SCRIPT_OK, SCRIPT_ERROR, SCRIPT_ABORTED } script_status_t;

typedef struct {
    void *ctx;
    const char *root;
    void (*print)(void *ctx, const char *text);
    /* Polled while the script runs; true stops it. */
    bool (*aborted)(void *ctx);
    void (*sleep_ms)(void *ctx, unsigned ms);
    unsigned (*millis)(void *ctx);
    void (*sound)(void *ctx, int kind);                      /* 0 beep, 1 error */
    bool (*ask)(void *ctx, const char *prompt, char *out, size_t capacity);
} script_host_t;

/*
 * Run source as a chunk called name.  On SCRIPT_ERROR, message holds Lua's
 * error text (with the line); on SCRIPT_ABORTED, a short note.
 */
script_status_t script_run(const script_host_t *host, const char *source, size_t length,
                           const char *name, char *message, size_t capacity);

/* Whether the script API may touch this path (exposed for the tests). */
bool script_path_allowed(const char *relative);

#endif
