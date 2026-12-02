#ifndef COYOTE_SCRIPT_MODE_H
#define COYOTE_SCRIPT_MODE_H

#include <stddef.h>

/*
 * Running Lua scripts on the device.  A script takes the screen for its output
 * and ends with a key press; Esc stops one that is still running.  The caller
 * redraws its own mode afterwards.
 */

/* Run source (a script's text) under name. */
void script_mode_run_source(const char *source, size_t length, const char *name);

/* Pick a .lua file from /coyote and run it. */
void script_mode_run_menu(void);

#endif
