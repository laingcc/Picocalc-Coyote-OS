#include "bt/bt_name.h"

#include <string.h>

#include "storage/file_store.h"

static char name[BT_NAME_MAX + 1] = BT_NAME_DEFAULT;

const char *bt_name_get(void) { return name; }

bool bt_name_set(const char *candidate) {
    size_t length;

    if (candidate == NULL) return false;
    length = strlen(candidate);
    if (length == 0u || length > BT_NAME_MAX) return false;
    for (size_t i = 0u; i < length; i++) {
        if ((unsigned char)candidate[i] < 32u || (unsigned char)candidate[i] > 126u) return false;
    }
    memcpy(name, candidate, length + 1u);
    return true;
}

void bt_name_load(const char *dir) {
    char path[FILE_STORE_PATH_CAPACITY], line[BT_NAME_MAX + 3];
    FILE *file;
    size_t length;

    if (file_store_path(path, dir, BT_NAME_FILE_NAME) != 0) return;
    file = file_store_open(path);
    if (file == NULL) return;
    if (fgets(line, sizeof(line), file) != NULL) {
        length = strlen(line);
        while (length > 0u && (line[length - 1u] == '\n' || line[length - 1u] == '\r')) line[--length] = '\0';
        bt_name_set(line);
    }
    fclose(file);
}

bool bt_name_save(const char *dir) {
    char path[FILE_STORE_PATH_CAPACITY], text[BT_NAME_MAX + 2];
    size_t length = strlen(name);

    if (file_store_path(path, dir, BT_NAME_FILE_NAME) != 0) return false;
    memcpy(text, name, length);
    text[length] = '\n';
    return file_store_write_atomic(path, text, length + 1u) == 0;
}
