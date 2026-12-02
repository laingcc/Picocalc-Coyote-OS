#ifndef COYOTE_SCRIPT_CAPTURE_H
#define COYOTE_SCRIPT_CAPTURE_H

#include "script/script.h"

/*
 * Run a script with its output collected instead of shown, for a caller that
 * is not a person at the screen (the chat agent).  It takes the same host as
 * script_run for the clock, sleeping, sound and the root directory; print goes
 * to the output buffer (what does not fit is dropped).  ask() goes to the base
 * host's ask, so the person at the device answers it (nil when the host has
 * none, or they press Esc); the time they take does not count against the
 * limit below.
 *
 * A script that runs longer than time_limit_ms is stopped, so an agent's loop
 * cannot hang the device.  base->aborted still applies (a person pressing Esc);
 * *stopped_by_user tells the two apart.
 */
script_status_t script_capture(const script_host_t *base, unsigned time_limit_ms,
                               const char *source, size_t length, const char *name,
                               char *output, size_t output_capacity, size_t *output_length,
                               char *message, size_t message_capacity, bool *stopped_by_user);

#endif
