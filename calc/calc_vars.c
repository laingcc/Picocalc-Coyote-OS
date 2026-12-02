#include "calc/calc_vars.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct {
    char name[CALC_VAR_NAME_MAX + 1];
    double value;
} vars[CALC_VARS_MAX];
static int var_count;

void calc_vars_clear(void) { var_count = 0; }
int calc_vars_count(void) { return var_count; }
const char *calc_vars_name(int index) { return vars[index].name; }
double calc_vars_value(int index) { return vars[index].value; }

static int find(const char *name) {
    for (int i = 0; i < var_count; i++)
        if (strcmp(vars[i].name, name) == 0) return i;
    return -1;
}

/* Fill table with the variables (and extra); returns how many. */
static int bind(te_variable *table, const char *extra_name, const double *extra) {
    int n = 0;
    for (int i = 0; i < var_count; i++) { if (extra_name && strcmp(vars[i].name, extra_name) == 0) continue; table[n].name = vars[i].name; table[n].address = &vars[i].value; table[n].type = TE_VARIABLE; table[n].context = NULL; n++; }
    if (extra_name) { table[n].name = extra_name; table[n].address = extra; table[n].type = TE_VARIABLE; table[n].context = NULL; n++; }
    return n;
}

te_expr *calc_compile(const char *expression, const char *extra_name, const double *extra) {
    te_variable table[CALC_VARS_MAX + 1];
    int error = 0, n = bind(table, extra_name, extra);
    te_expr *e = te_compile(expression, table, n, &error);
    if (error) { if (e) te_free(e); return NULL; }
    return e;
}

/* True when the parser already gives this name a meaning. */
static bool reserved(const char *name) {
    char text[CALC_VAR_NAME_MAX + 8];

    for (int i = 0; i < 3; i++) {
        int error = 0;
        te_expr *e;
        if (i == 0) snprintf(text, sizeof(text), "%s", name);
        else if (i == 1) snprintf(text, sizeof(text), "%s(1)", name);
        else snprintf(text, sizeof(text), "%s(1,1)", name);
        e = te_compile(text, NULL, 0, &error);
        if (e) te_free(e);
        if (!error) return true;
    }
    return false;
}

static double store(const char *name, double value) {
    int at = find(name);

    if (isnan(value)) return NAN;
    if (at < 0) {
        if (var_count >= CALC_VARS_MAX) return NAN;
        at = var_count++;
        strcpy(vars[at].name, name);
    }
    vars[at].value = value;
    return value;
}

/* If line is `name = rest`, copy name out and return the start of rest. */
static const char *split_assignment(const char *line, char *name) {
    const char *p = line;
    size_t n = 0;

    while (isspace((unsigned char)*p)) p++;
    if (!(isalpha((unsigned char)*p) || *p == '_')) return NULL;
    while (isalnum((unsigned char)*p) || *p == '_') {
        if (n >= CALC_VAR_NAME_MAX) return NULL;
        name[n++] = *p++;
    }
    name[n] = '\0';
    while (isspace((unsigned char)*p)) p++;
    if (*p != '=') return NULL;
    p++;
    return p;
}

double calc_eval(const char *line) {
    char name[CALC_VAR_NAME_MAX + 1];
    const char *rest = split_assignment(line, name);
    te_expr *e;
    double value;

    if (rest != NULL) {
        if (reserved(name)) return NAN;
        line = rest;
    }
    e = calc_compile(line, NULL, NULL);
    if (e == NULL) return NAN;
    value = te_eval(e);
    te_free(e);
    if (isnan(value)) return NAN;
    if (rest != NULL && isnan(store(name, value))) return NAN;
    store("ans", value);
    return value;
}
