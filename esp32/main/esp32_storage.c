/*
 * Storage: a FAT filesystem in the module's flash ("storage" in
 * partitions.csv), wear-levelled, mounted at /coyote.  That is the directory
 * the shared code keeps everything in on the PicoCalc's SD card, so no paths
 * change.  It is internal flash, not a removable card, so a blank or damaged
 * partition is formatted.
 */

#include "platform/platform.h"

#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "wear_levelling.h"

static const char *TAG = "storage";
static wl_handle_t wl = WL_INVALID_HANDLE;

bool plat_fs_init(void) {
    const esp_vfs_fat_mount_config_t cfg = {
        .max_files = 6,
        .format_if_mount_failed = true,
        .allocation_unit_size = 4096,
    };
    esp_err_t err = esp_vfs_fat_spiflash_mount_rw_wl("/coyote", "storage", &cfg, &wl);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "FAT mounted at /coyote");
    return true;
}
