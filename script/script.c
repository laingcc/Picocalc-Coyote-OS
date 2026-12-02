#include "script/script.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "storage/file_store.h"

#define HOOK_INTERVAL 1000
#define PATH_MAX_LEN 96

/* One scratch buffer for every file operation: a script runs one at a time, and
 * Lua copies what it loads, so none of them is still using it when another starts. */
static char scratch[SCRIPT_FILE_MAX + 1u];

typedef struct {
    const script_host_t *host;
    size_t used;
    bool aborted;
} state_t;

/* ---- memory ---------------------------------------------------------------
 * Lua's heap is capped so a runaway script cannot take the device's memory. */

static void *limited_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    state_t *st = ud;

    if (ptr == NULL) osize = 0u;
    if (nsize == 0u) { free(ptr); st->used -= osize; return NULL; }
    if (st->used - osize + nsize > SCRIPT_MEMORY_LIMIT) return NULL;
    ptr = realloc(ptr, nsize);
    if (ptr != NULL) st->used = st->used - osize + nsize;
    return ptr;
}

static state_t *state_of(lua_State *L) {
    void *ud;
    lua_getallocf(L, &ud);
    return ud;
}

static void hook(lua_State *L, lua_Debug *ar) {
    state_t *st = state_of(L);
    (void)ar;
    if (st->host->aborted != NULL && st->host->aborted(st->host->ctx)) {
        st->aborted = true;
        luaL_error(L, "stopped");
    }
}

/* ---- paths ---------------------------------------------------------------- */

static bool ends_with(const char *text, const char *suffix) {
    size_t n = strlen(text), m = strlen(suffix);
    if (m > n) return false;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)text[n - m + i]) != suffix[i]) return false;
    return true;
}

/* The settings and the store's scratch files stay out of reach. */
static bool protected_name(const char *name) {
    return strcasecmp(name, "ai.ini") == 0 || strcasecmp(name, "bluetooth.ini") == 0 ||
           ends_with(name, ".bak") || ends_with(name, ".tmp");
}

bool script_path_allowed(const char *path) {
    const char *part = path;

    if (path == NULL || path[0] == '\0' || strlen(path) >= PATH_MAX_LEN) return false;
    if (path[0] == '/' || strchr(path, '\\') != NULL || strchr(path, ':') != NULL) return false;
    for (const char *p = path;; p++) {
        if (*p == '/' || *p == '\0') {
            size_t n = (size_t)(p - part);
            if (n == 0u || (n == 1u && part[0] == '.') || (n == 2u && part[0] == '.' && part[1] == '.')) return false;
            if (*p == '\0') return !protected_name(part);
            part = p + 1;
        } else if ((unsigned char)*p < 32u) {
            return false;
        }
    }
}

static const char *resolve(lua_State *L, const char *relative, char *out, size_t capacity) {
    state_t *st = state_of(L);

    if (!script_path_allowed(relative)) return NULL;
    return snprintf(out, capacity, "%s/%s", st->host->root, relative) < (int)capacity ? out : NULL;
}

static int fail(lua_State *L, const char *message) {
    lua_pushnil(L);
    lua_pushstring(L, message);
    return 2;
}

/* ---- fs ------------------------------------------------------------------- */

static bool read_file(const char *path, char *data, size_t capacity, size_t *length) {
    FILE *file = file_store_open(path);
    if (file == NULL) return false;
    *length = fread(data, 1, capacity, file);
    fclose(file);
    return true;
}

static int fs_read(lua_State *L) {
    char path[128];
    size_t length;

    if (resolve(L, luaL_checkstring(L, 1), path, sizeof(path)) == NULL) return fail(L, "path not allowed");
    if (!read_file(path, scratch, SCRIPT_FILE_MAX + 1u, &length)) return fail(L, "cannot open");
    if (length > SCRIPT_FILE_MAX) return fail(L, "file too large");
    lua_pushlstring(L, scratch, length);
    return 1;
}

static int write_text(lua_State *L, const char *relative, const char *data, size_t length) {
    char path[128];

    if (resolve(L, relative, path, sizeof(path)) == NULL) return fail(L, "path not allowed");
    if (length > SCRIPT_FILE_MAX) return fail(L, "too large");
    if (file_store_write_atomic(path, data, length) != 0) return fail(L, "cannot write");
    lua_pushboolean(L, 1);
    return 1;
}

static int fs_write(lua_State *L) {
    size_t length;
    const char *data = luaL_checklstring(L, 2, &length);
    return write_text(L, luaL_checkstring(L, 1), data, length);
}

static int fs_append(lua_State *L) {
    char path[128];
    size_t have = 0u, add;
    const char *relative = luaL_checkstring(L, 1), *more = luaL_checklstring(L, 2, &add);

    if (resolve(L, relative, path, sizeof(path)) == NULL) return fail(L, "path not allowed");
    read_file(path, scratch, SCRIPT_FILE_MAX + 1u, &have);
    if (have + add > SCRIPT_FILE_MAX) return fail(L, "too large");
    memcpy(scratch + have, more, add);
    return write_text(L, relative, scratch, have + add);
}

static int fs_delete(lua_State *L) {
    char path[128];

    if (resolve(L, luaL_checkstring(L, 1), path, sizeof(path)) == NULL) return fail(L, "path not allowed");
    if (remove(path) != 0) return fail(L, "cannot delete");
    lua_pushboolean(L, 1);
    return 1;
}

static int fs_exists(lua_State *L) {
    char path[128];
    FILE *file;

    if (resolve(L, luaL_checkstring(L, 1), path, sizeof(path)) == NULL) { lua_pushboolean(L, 0); return 1; }
    file = file_store_open(path);
    if (file != NULL) fclose(file);
    lua_pushboolean(L, file != NULL);
    return 1;
}

static int fs_list(lua_State *L) {
    char path[128];
    const char *relative = luaL_optstring(L, 1, "");
    state_t *st = state_of(L);
    DIR *dir;
    struct dirent *entry;
    int n = 0;

    if (relative[0] == '\0') snprintf(path, sizeof(path), "%s", st->host->root);
    else if (resolve(L, relative, path, sizeof(path)) == NULL) return fail(L, "path not allowed");
    dir = opendir(path);
    if (dir == NULL) return fail(L, "cannot open");
    lua_newtable(L);
    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;
        if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) continue;
        if (protected_name(name)) continue;
        lua_pushstring(L, name);
        lua_rawseti(L, -2, ++n);
    }
    closedir(dir);
    return 1;
}

/* Run another saved script; its return values come back. */
static int do_file(lua_State *L) {
    char path[128];
    size_t length;
    const char *relative = luaL_checkstring(L, 1);
    int before = lua_gettop(L);

    if (resolve(L, relative, path, sizeof(path)) == NULL) return luaL_error(L, "path not allowed: %s", relative);
    if (!read_file(path, scratch, SCRIPT_FILE_MAX + 1u, &length)) return luaL_error(L, "cannot open %s", relative);
    if (length > SCRIPT_FILE_MAX) return luaL_error(L, "%s is too large", relative);
    lua_pushfstring(L, "=%s", relative);
    if (luaL_loadbufferx(L, scratch, length, lua_tostring(L, -1), "t") != LUA_OK) return lua_error(L);
    lua_remove(L, -2);
    lua_call(L, 0, LUA_MULTRET);
    return lua_gettop(L) - before;
}

/* ---- the rest of the host interface ---------------------------------------- */

static int api_print(lua_State *L) {
    state_t *st = state_of(L);
    int n = lua_gettop(L);
    luaL_Buffer line;

    luaL_buffinit(L, &line);
    for (int i = 1; i <= n; i++) {
        size_t length;
        const char *text = luaL_tolstring(L, i, &length);
        if (i > 1) luaL_addchar(&line, '\t');
        luaL_addlstring(&line, text, length);
        lua_pop(L, 1);
    }
    luaL_addchar(&line, '\n');
    luaL_pushresult(&line);
    if (st->host->print != NULL) st->host->print(st->host->ctx, lua_tostring(L, -1));
    return 0;
}

static int api_ask(lua_State *L) {
    state_t *st = state_of(L);
    char text[96];

    if (st->host->ask == NULL || !st->host->ask(st->host->ctx, luaL_optstring(L, 1, ""), text, sizeof(text))) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, text);
    return 1;
}

static int api_sleep(lua_State *L) {
    state_t *st = state_of(L);
    lua_Integer ms = luaL_checkinteger(L, 1);

    /* In short steps, so Esc can stop even a very long sleep. */
    while (ms > 0) {
        unsigned step = ms > 50 ? 50u : (unsigned)ms;
        if (st->host->sleep_ms != NULL) st->host->sleep_ms(st->host->ctx, step);
        ms -= step;
        hook(L, NULL);
    }
    hook(L, NULL);
    return 0;
}

/* load(text [, name]): compile a string of Lua, as a function, or nil and the
 * reason.  Text only, never a binary chunk: that is what lets a script build
 * its own eval loop without being able to hand Lua bytecode it did not write. */
static int api_load(lua_State *L) {
    size_t length;
    const char *text = luaL_checklstring(L, 1, &length);
    const char *name = luaL_optstring(L, 2, "=load");

    if (luaL_loadbufferx(L, text, length, name, "t") == LUA_OK) return 1;
    lua_pushnil(L);
    lua_insert(L, -2);
    return 2;
}

static int api_millis(lua_State *L) {
    state_t *st = state_of(L);
    lua_pushinteger(L, st->host->millis != NULL ? (lua_Integer)st->host->millis(st->host->ctx) : 0);
    return 1;
}

static int api_beep(lua_State *L) {
    state_t *st = state_of(L);
    if (st->host->sound != NULL) st->host->sound(st->host->ctx, 0);
    return 0;
}

static int api_error_sound(lua_State *L) {
    state_t *st = state_of(L);
    if (st->host->sound != NULL) st->host->sound(st->host->ctx, 1);
    return 0;
}

static void open_libs(lua_State *L) {
    static const luaL_Reg libs[] = {
        {LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine}, {LUA_TABLIBNAME, luaopen_table},
        {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8},
        {NULL, NULL}
    };
    static const luaL_Reg fs[] = {
        {"list", fs_list}, {"read", fs_read}, {"write", fs_write}, {"append", fs_append},
        {"delete", fs_delete}, {"exists", fs_exists}, {NULL, NULL}
    };
    static const luaL_Reg sound[] = {{"beep", api_beep}, {"error", api_error_sound}, {NULL, NULL}};
    static const char *const removed[] = {"load", "loadfile", "loadstring", "dofile", "collectgarbage", "print", NULL};

    for (const luaL_Reg *lib = libs; lib->func != NULL; lib++) {
        luaL_requiref(L, lib->name, lib->func, 1);
        lua_pop(L, 1);
    }
    for (int i = 0; removed[i] != NULL; i++) { lua_pushnil(L); lua_setglobal(L, removed[i]); }
    luaL_newlib(L, fs); lua_setglobal(L, "fs");
    luaL_newlib(L, sound); lua_setglobal(L, "sound");
    lua_register(L, "print", api_print);
    lua_register(L, "ask", api_ask);
    lua_register(L, "sleep", api_sleep);
    lua_register(L, "millis", api_millis);
    lua_register(L, "dofile", do_file);
    lua_register(L, "load", api_load);
}

/* ---- running ---------------------------------------------------------------- */

static int message_handler(lua_State *L) {
    const char *text = lua_tostring(L, 1);
    if (text == NULL) text = "error";
    lua_pushstring(L, text);
    return 1;
}

static int run_chunk(lua_State *L, const char *source, size_t length, const char *name) {
    int base = lua_gettop(L);
    char chunk[PATH_MAX_LEN + 2];

    snprintf(chunk, sizeof(chunk), "=%s", name);   /* "=" shows the name as it is */
    lua_pushcfunction(L, message_handler);
    if (luaL_loadbufferx(L, source, length, chunk, "t") != LUA_OK) { lua_remove(L, base + 1); return LUA_ERRSYNTAX; }
    return lua_pcall(L, 0, 0, base + 1);
}

/* ---- sessions ---------------------------------------------------------------
 * A session is one Lua state that stays open between calls: what a line
 * defines, the next can use.  script_run is a session that runs one script. */

struct script_session {
    state_t st;
    lua_State *L;
    bool open;
};

static script_session_t the_session;   /* one at a time: the memory budget is for one */

static script_status_t chunk_status(script_session_t *s, int rc, char *message, size_t capacity) {
    if (rc == LUA_OK) return SCRIPT_OK;
    if (s->st.aborted) {
        snprintf(message, capacity, "stopped");
        return SCRIPT_ABORTED;
    }
    snprintf(message, capacity, "%s", lua_tostring(s->L, -1) != NULL ? lua_tostring(s->L, -1) : "error");
    lua_pop(s->L, 1);
    return SCRIPT_ERROR;
}

script_session_t *script_session_open(const script_host_t *host, char *message, size_t capacity) {
    script_session_t *s = &the_session;
    char path[128];
    size_t init_len;

    if (s->open || host == NULL) return NULL;
    memset(s, 0, sizeof(*s));
    s->st.host = host;
    s->L = lua_newstate(limited_alloc, &s->st);
    if (capacity > 0u) message[0] = '\0';
    if (s->L == NULL) {
        snprintf(message, capacity, "out of memory");
        return NULL;
    }
    s->open = true;
    open_libs(s->L);
    lua_sethook(s->L, hook, LUA_MASKCOUNT, HOOK_INTERVAL);

    if (snprintf(path, sizeof(path), "%s/init.lua", host->root) < (int)sizeof(path) &&
        read_file(path, scratch, SCRIPT_FILE_MAX, &init_len)) {
        int rc = run_chunk(s->L, scratch, init_len, "init.lua");
        if (rc != LUA_OK) {
            script_status_t status = chunk_status(s, rc, message, capacity);
            (void)status;
            script_session_close(s);
            return NULL;
        }
    }
    return s;
}

void script_session_close(script_session_t *s) {
    if (s == NULL || !s->open) return;
    lua_close(s->L);
    s->L = NULL;
    s->open = false;
}

script_status_t script_session_run(script_session_t *s, const char *source, size_t length,
                                   const char *name, char *message, size_t capacity) {
    s->st.aborted = false;
    return chunk_status(s, run_chunk(s->L, source, length, name), message, capacity);
}

/* Print the values a line left on the stack, as lua.c does. */
static void print_results(script_session_t *s, int count) {
    lua_State *L = s->L;

    if (count <= 0) return;
    lua_getglobal(L, "print");
    lua_insert(L, lua_gettop(L) - count);
    lua_pcall(L, count, 0, 0);
}

script_status_t script_session_eval(script_session_t *s, const char *line, size_t length,
                                    char *message, size_t capacity, bool *incomplete) {
    lua_State *L = s->L;
    int base = lua_gettop(L), rc;
    luaL_Buffer expr;

    if (incomplete != NULL) *incomplete = false;
    if (capacity > 0u) message[0] = '\0';
    s->st.aborted = false;

    /* First as an expression, so "1+2" shows 3; failing that, as statements. */
    luaL_buffinit(L, &expr);
    luaL_addstring(&expr, "return ");
    luaL_addlstring(&expr, line, length);
    luaL_pushresult(&expr);
    rc = luaL_loadbufferx(L, lua_tostring(L, -1), lua_rawlen(L, -1), "=repl", "t");
    lua_remove(L, base + 1);               /* the "return ..." text */
    if (rc != LUA_OK) {
        lua_pop(L, 1);                     /* its error: the statement form says what is wrong */
        rc = luaL_loadbufferx(L, line, length, "=repl", "t");
        if (rc != LUA_OK) {
            const char *text = lua_tostring(L, -1);
            size_t n = text != NULL ? strlen(text) : 0u;
            if (incomplete != NULL && n >= 5u && strcmp(text + n - 5u, "<eof>") == 0) *incomplete = true;
            snprintf(message, capacity, "%s", text != NULL ? text : "error");
            lua_settop(L, base);
            return SCRIPT_ERROR;
        }
    }
    lua_pushcfunction(L, message_handler);
    lua_insert(L, base + 1);
    rc = lua_pcall(L, 0, LUA_MULTRET, base + 1);
    lua_remove(L, base + 1);
    if (rc == LUA_OK) {
        print_results(s, lua_gettop(L) - base);
        lua_settop(L, base);
        return SCRIPT_OK;
    }
    {
        script_status_t status = chunk_status(s, rc, message, capacity);
        lua_settop(L, base);
        return status;
    }
}

script_status_t script_run(const script_host_t *host, const char *source, size_t length,
                           const char *name, char *message, size_t capacity) {
    script_session_t *s = script_session_open(host, message, capacity);
    script_status_t status;

    if (s == NULL) return SCRIPT_ERROR;
    status = script_session_run(s, source, length, name, message, capacity);
    script_session_close(s);
    return status;
}
