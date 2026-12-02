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

/*
 * Run source for the chat agent: nothing is drawn, the output is collected
 * into output, and the script is stopped after time_limit_ms (or by Esc).  The
 * result is as for script_capture; *stopped_by_user says whether Esc did it.
 */
#include "script/script.h"
script_status_t script_mode_run_agent(const char *source, size_t length, unsigned time_limit_ms,
                                      char *output, size_t output_capacity, size_t *output_length,
                                      char *message, size_t message_capacity, bool *stopped_by_user);

/*
 * The Lua console (REPL): type a line, see its result at once.  What one line
 * defines the next can use, until the console is left with Esc on an empty
 * line.  Esc while a line is running stops it.  The caller redraws its mode.
 */
void script_mode_repl(void);

/* Pick a .lua file from /coyote and run it. */
void script_mode_run_menu(void);

#endif
