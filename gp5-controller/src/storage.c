#include "storage.h"

#include <errno.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kvss/nvs.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>

LOG_MODULE_REGISTER(gp5_storage, LOG_LEVEL_INF);

#define MAP_ID 1
#define SELECTION_ID 2

static struct nvs_fs fs;
static bool ready;

int gp5_storage_init(struct gp5_presets *presets)
{
    struct flash_pages_info info;
    fs.flash_device = PARTITION_DEVICE(storage_partition);
    fs.offset = PARTITION_OFFSET(storage_partition);
    if (!device_is_ready(fs.flash_device)) {
        LOG_ERR("Preset flash device not ready");
        return -ENODEV;
    }
    int err = flash_get_page_info_by_offs(fs.flash_device, fs.offset, &info);
    if (err != 0) {
        LOG_ERR("Cannot get preset flash geometry: %d", err);
        return err;
    }
    fs.sector_size = info.size;
    fs.sector_count = PARTITION_SIZE(storage_partition) / info.size;
    err = nvs_mount(&fs);
    if (err != 0) {
        LOG_ERR("Cannot mount preset flash: %d", err);
        return err;
    }
    ready = true;
    uint8_t map[GP5_MAP_SIZE];
    ssize_t length = nvs_read(&fs, MAP_ID, map, sizeof(map));
    if (length < 0 && length != -ENOENT) {
        LOG_ERR("Cannot read saved preset map: %d", (int)length);
        return (int)length;
    }
    if (length != -ENOENT) {
        if (!gp5_map_valid(map, (size_t)length)) {
            LOG_ERR("Saved preset map is invalid, length %d", (int)length);
            return -EINVAL;
        }
        memcpy(presets->map, map, sizeof(map));
    }
    uint8_t selection[2];
    length = nvs_read(&fs, SELECTION_ID, selection, sizeof(selection));
    if (length == -ENOENT) {
        return 0;
    }
    if (length < 0) {
        LOG_ERR("Cannot read saved selection: %d", (int)length);
        return (int)length;
    }
    if (length != sizeof(selection) || !gp5_selection_valid(selection[0], selection[1])) {
        LOG_ERR("Saved selection is invalid, length %d", (int)length);
        return -EINVAL;
    }
    presets->group = selection[0];
    presets->slot = selection[1];
    return 0;
}

bool gp5_storage_save(const uint8_t *map, size_t length, void *context)
{
    ARG_UNUSED(context);
    if (!ready) {
        LOG_ERR("Preset storage is unavailable");
        return false;
    }
    ssize_t result = nvs_write(&fs, MAP_ID, map, length);
    if (result != 0 && result != (ssize_t)length) {
        LOG_ERR("Preset map commit failed: %d", (int)result);
        return false;
    }
    return true;
}

int gp5_storage_save_selection(const struct gp5_presets *presets)
{
    if (!ready) {
        LOG_ERR("Preset storage is unavailable");
        return -ENODEV;
    }
    if (!gp5_selection_valid(presets->group, presets->slot)) {
        LOG_ERR("Cannot save invalid selection");
        return -EINVAL;
    }
    const uint8_t selection[] = {presets->group, presets->slot};
    ssize_t result = nvs_write(&fs, SELECTION_ID, selection, sizeof(selection));
    if (result != 0 && result != sizeof(selection)) {
        LOG_ERR("Selection commit failed: %d", (int)result);
        return result < 0 ? (int)result : -EIO;
    }
    return 0;
}
