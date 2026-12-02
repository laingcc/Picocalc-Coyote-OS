#ifndef COYOTE_BT_NAME_H
#define COYOTE_BT_NAME_H

#include <stdbool.h>

/*
 * The name the Bluetooth keyboard advertises, kept in <dir>/bluetooth.ini.
 *
 * It rides in the same 31-byte advertising packet as the flags, the HID service
 * and the appearance, which leaves room for BT_NAME_MAX characters.  Only
 * stdio and file_store are used, so the module builds for the host tests too.
 */

#define BT_NAME_FILE_NAME "bluetooth.ini"
#define BT_NAME_MAX 18
#define BT_NAME_DEFAULT "PicoCalc Keyboard"

/* The current name; never NULL, never empty. */
const char *bt_name_get(void);

/* Printable ASCII, 1 to BT_NAME_MAX characters.  Anything else is refused and
 * the name is left as it was. */
bool bt_name_set(const char *name);

/* Read <dir>/bluetooth.ini.  A missing or unusable file leaves the default. */
void bt_name_load(const char *dir);

/* Write the current name to <dir>/bluetooth.ini.  Returns false on failure. */
bool bt_name_save(const char *dir);

#endif
