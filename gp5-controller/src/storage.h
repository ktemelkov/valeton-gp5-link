#ifndef GP5_STORAGE_H
#define GP5_STORAGE_H

#include "preset.h"

int gp5_storage_init(struct gp5_presets *presets);
bool gp5_storage_save(const uint8_t *map, size_t length, void *context);
int gp5_storage_save_selection(const struct gp5_presets *presets);

#endif
