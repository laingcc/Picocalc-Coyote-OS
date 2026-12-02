#define _DEFAULT_SOURCE
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "bt/bt_name.h"
#include "test_util.h"

void test_bt_name(void) {
    char dir[] = "/tmp/coyote_bt_name_XXXXXX";

    CHECK_STR_EQ(bt_name_get(), BT_NAME_DEFAULT);
    CHECK(!bt_name_set(""));
    CHECK(!bt_name_set(NULL));
    CHECK(!bt_name_set("this name is far too long"));
    CHECK(!bt_name_set("tab\there"));
    CHECK_STR_EQ(bt_name_get(), BT_NAME_DEFAULT);

    CHECK(bt_name_set("Desk Calc"));
    CHECK_STR_EQ(bt_name_get(), "Desk Calc");
    CHECK(bt_name_set("123456789012345678"));   /* exactly BT_NAME_MAX */

    if (mkdtemp(dir) != NULL) {
        CHECK(bt_name_set("Desk Calc"));
        CHECK(bt_name_save(dir));
        CHECK(bt_name_set("Other"));
        bt_name_load(dir);
        CHECK_STR_EQ(bt_name_get(), "Desk Calc");
    }
    bt_name_load("/nonexistent/dir");
    CHECK_STR_EQ(bt_name_get(), "Desk Calc");
    bt_name_set(BT_NAME_DEFAULT);
}
