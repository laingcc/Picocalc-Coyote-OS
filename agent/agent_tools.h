#ifndef COYOTE_AGENT_TOOLS_H
#define COYOTE_AGENT_TOOLS_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Device tools for the chat agent.
 *
 * The agent has one tool: it writes a Lua script in a ```lua block, the device
 * runs it (script/script_capture.c, with the same sandbox as any script) and
 * the output goes back as the next message.  Because it is plain text in the
 * transcript it works with every provider; no provider needs tool-calling.
 * Scripts can read and write files under /coyote, so a script that saves
 * itself with fs.write is a function kept for later.
 *
 * The tools are off until a caller turns them on, so nothing changes for code
 * that never does.  When they are on, the usage text is added to the system
 * prompt of every request.
 */

/* Scripts the agent may run for one message of the user's; the output of each
 * goes back to it, so this is also the number of round trips. */
#define AGENT_MAX_STEPS 6
/* Longest message built from a script's result (the composer holds 511). */
#define AGENT_RESULT_MAX 480
/* How long one script may run before it is stopped. */
#define AGENT_SCRIPT_TIME_MS 10000u

bool agent_tools_enabled(void);
void agent_tools_set_enabled(bool enabled);

/*
 * The system prompt to send: user_prompt (may be NULL or empty) followed by
 * the tool instructions when the tools are enabled, otherwise user_prompt
 * itself.  The text lives in a static buffer valid until the next call.
 */
const char *agent_system_prompt(const char *user_prompt);

/*
 * The first complete ```lua block in reply: points code at its first
 * character and gives its length.  A block that is not closed (a reply that
 * ran out) or is empty is not found.
 */
bool agent_find_script(const char *reply, size_t length, const char **code, size_t *code_length);

/*
 * The message that gives a script's result back: its output, or the error, as
 * "Output:" / "Error:" text cut to fit capacity (with a marker when it was).
 * Returns the length written.
 */
size_t agent_format_result(const char *output, size_t output_length, const char *error,
                           char *out, size_t capacity);

#endif
