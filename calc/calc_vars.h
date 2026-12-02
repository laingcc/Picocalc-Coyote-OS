#ifndef COYOTE_CALC_VARS_H
#define COYOTE_CALC_VARS_H

#include <stdbool.h>
#include "tinyexpr/tinyexpr.h"

/*
 * The calculator's variables, shared by its tabs like a REPL's.
 *
 *   a=17        stores 17 in a and gives 17
 *   a*2+1       uses it
 *   ans         the result of the last successful line
 *
 * A name is a letter or underscore followed by letters, digits and underscores.
 * Names the expression parser already owns (pi, e, sin, ...) cannot be assigned.
 */

#define CALC_VARS_MAX 16
#define CALC_VAR_NAME_MAX 12

/* Evaluate a line, which may be an assignment.  NaN on any error, in which case
 * nothing is stored. */
double calc_eval(const char *line);

/* Compile an expression that may use the variables and one more, `extra_name`
 * (the graph's x), bound to *extra.  NULL on error; free with te_free. */
te_expr *calc_compile(const char *expression, const char *extra_name, const double *extra);

/* Forget every variable. */
void calc_vars_clear(void);

/* Inspect, for the tests and a listing: the count, and the nth name and value. */
int calc_vars_count(void);
const char *calc_vars_name(int index);
double calc_vars_value(int index);

#endif
