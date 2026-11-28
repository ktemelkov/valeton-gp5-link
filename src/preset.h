#ifndef GP5_PRESET_H
#define GP5_PRESET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GP5_MAP_SIZE 128
#define GP5_PACKET_SIZE 24

struct gp5_presets {
    uint8_t map[GP5_MAP_SIZE];
    uint8_t group;
    uint8_t slot;
};

typedef bool (*gp5_save_fn)(const uint8_t *map, size_t length, void *context);

void gp5_presets_init(struct gp5_presets *presets);
bool gp5_map_valid(const uint8_t *map, size_t length);
bool gp5_packet(uint8_t preset, uint8_t packet[GP5_PACKET_SIZE]);
bool gp5_selection_valid(uint8_t group, uint8_t slot);
bool gp5_current_preset(const struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE]);
bool gp5_next_preset(struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE]);
bool gp5_next_group(struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE]);
bool gp5_extended_group(struct gp5_presets *presets, uint8_t group,
                        uint8_t packet[GP5_PACKET_SIZE]);
size_t gp5_handle_api(struct gp5_presets *presets, const uint8_t *request,
                      size_t length, uint8_t response[4 + GP5_MAP_SIZE],
                      gp5_save_fn save, void *context);

#endif
