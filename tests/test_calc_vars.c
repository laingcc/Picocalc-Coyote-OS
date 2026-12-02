#include <math.h>

#include "calc/calc_vars.h"
#include "test_util.h"

void test_calc_vars(void) {
    calc_vars_clear();

    CHECK(calc_eval("2+3") == 5.0);
    CHECK(isnan(calc_eval("2+")));
    CHECK(isnan(calc_eval("b")));              /* not defined yet */

    CHECK(calc_eval("a=17") == 17.0);
    CHECK(calc_eval("a*2+1") == 35.0);
    CHECK(calc_eval(" b = a / 2 ") == 8.5);
    CHECK(calc_eval("a+b") == 25.5);
    CHECK(calc_eval("a=a+1") == 18.0);         /* reassigning, from itself */
    CHECK(calc_eval("a") == 18.0);
    CHECK(calc_eval("ans") == 18.0);           /* the last result */
    CHECK(calc_eval("ans*2") == 36.0);
    CHECK(calc_eval("long_name_1=3") == 3.0);
    CHECK(calc_eval("sin(0)+a") == 18.0);

    /* A failed line stores nothing. */
    CHECK(isnan(calc_eval("c=1+")));
    CHECK(isnan(calc_eval("c")));
    CHECK(isnan(calc_eval("a=")));
    CHECK(calc_eval("a") == 18.0);

    /* Names the parser owns cannot be taken. */
    CHECK(isnan(calc_eval("pi=3")));
    CHECK(isnan(calc_eval("e=1")));
    CHECK(isnan(calc_eval("sin=1")));
    CHECK(isnan(calc_eval("pow=1")));
    CHECK(isnan(calc_eval("1a=1")));
    CHECK(isnan(calc_eval("averyveryverylongname=1")));
    CHECK(calc_eval("pi") > 3.14 && calc_eval("pi") < 3.15);

    /* The table fills up. */
    calc_vars_clear();
    for (int i = 0; i < CALC_VARS_MAX - 1; i++) {        /* ans takes one slot */
        char line[16];
        snprintf(line, sizeof(line), "v%d=%d", i, i);
        CHECK(calc_eval(line) == (double)i);
    }
    CHECK(isnan(calc_eval("overflow=1")));
    CHECK(calc_eval("v3*2") == 6.0);

    /* The graph's x, with variables in the expression; a variable x gives way. */
    calc_vars_clear();
    calc_eval("k=2");
    calc_eval("x=100");
    {
        double x = 4.0;
        te_expr *e = calc_compile("k*x", "x", &x);
        CHECK(e != NULL);
        if (e) { CHECK(te_eval(e) == 8.0); te_free(e); }
        CHECK(calc_compile("k*", "x", &x) == NULL);
    }
    calc_vars_clear();
}
