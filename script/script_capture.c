#include "script/script_capture.h"

#include <string.h>

typedef struct {
    const script_host_t *base;
    unsigned limit_ms;
    unsigned started;
    unsigned paused_ms;   /* time spent waiting for the person to answer: not the script's */
    bool timed_out;
    bool user_stopped;
    char *out;
    size_t capacity;   /* excluding the NUL */
    size_t length;
} capture_t;

static void cap_print(void *ctx, const char *text) {
    capture_t *c = ctx;
    size_t n = strlen(text), room = c->capacity - c->length;

    if (n > room) n = room;
    memcpy(c->out + c->length, text, n);
    c->length += n;
    c->out[c->length] = '\0';
}

static bool cap_aborted(void *ctx) {
    capture_t *c = ctx;

    if (c->base->millis != NULL && c->base->millis(c->base->ctx) - c->started - c->paused_ms > c->limit_ms) {
        c->timed_out = true;
        return true;
    }
    if (c->base->aborted != NULL && c->base->aborted(c->base->ctx)) {
        c->user_stopped = true;
        return true;
    }
    return false;
}

static void cap_sleep(void *ctx, unsigned ms) {
    capture_t *c = ctx;
    if (c->base->sleep_ms != NULL) c->base->sleep_ms(c->base->ctx, ms);
}

static unsigned cap_millis(void *ctx) {
    capture_t *c = ctx;
    return c->base->millis != NULL ? c->base->millis(c->base->ctx) : 0u;
}

static void cap_sound(void *ctx, int kind) {
    capture_t *c = ctx;
    if (c->base->sound != NULL) c->base->sound(c->base->ctx, kind);
}

/* The person at the device answers; the time they take is not counted against
 * the script's limit. */
static bool cap_ask(void *ctx, const char *prompt, char *out, size_t capacity) {
    capture_t *c = ctx;
    unsigned before = c->base->millis != NULL ? c->base->millis(c->base->ctx) : 0u;
    bool answered;

    if (c->base->ask == NULL) return false;
    answered = c->base->ask(c->base->ctx, prompt, out, capacity);
    if (c->base->millis != NULL) c->paused_ms += c->base->millis(c->base->ctx) - before;
    return answered;
}

script_status_t script_capture(const script_host_t *base, unsigned time_limit_ms,
                               const char *source, size_t length, const char *name,
                               char *output, size_t output_capacity, size_t *output_length,
                               char *message, size_t message_capacity, bool *stopped_by_user) {
    capture_t c = {base, time_limit_ms, 0u, 0u, false, false, output, output_capacity > 0u ? output_capacity - 1u : 0u, 0u};
    script_host_t host = {&c, base->root, cap_print, cap_aborted, cap_sleep, cap_millis, cap_sound, cap_ask};
    script_status_t status;

    if (output_capacity > 0u) output[0] = '\0';
    c.started = base->millis != NULL ? base->millis(base->ctx) : 0u;
    status = script_run(&host, source, length, name, message, message_capacity);
    if (status == SCRIPT_ABORTED && c.timed_out && message_capacity > 0u) {
        strncpy(message, "stopped: time limit", message_capacity - 1u);
        message[message_capacity - 1u] = '\0';
    }
    if (output_length != NULL) *output_length = c.length;
    if (stopped_by_user != NULL) *stopped_by_user = c.user_stopped;
    return status;
}
