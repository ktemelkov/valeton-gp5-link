#include "preset.h"

#include <string.h>

void gp5_presets_init(struct gp5_presets *presets)
{
    memset(presets, 0, sizeof(*presets));
    presets->map[0] = 0x80;
    presets->map[1] = 0x81;
    presets->map[8] = 0x83;
    presets->map[9] = 0x84;
    presets->map[10] = 0x01;
    const uint8_t group12[] = {0x8c, 0x82, 0x8c, 0x81, 0x8c, 0x82, 0};
    const uint8_t group13[] = {0x8b, 0};
    memcpy(&presets->map[12 * 8], group12, sizeof(group12));
    memcpy(&presets->map[13 * 8], group13, sizeof(group13));
}

bool gp5_map_valid(const uint8_t *map, size_t length)
{
    if (map == NULL || length != GP5_MAP_SIZE) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        if ((map[i] & 0x80) != 0 && (map[i] & 0x7f) >= 100) {
            return false;
        }
    }
    return true;
}

bool gp5_packet(uint8_t preset, uint8_t packet[GP5_PACKET_SIZE])
{
    if (preset >= 100 || packet == NULL) {
        return false;
    }
    const uint8_t raw[] = {0x01, 0x00, 0x06, 0x11, 0x43, preset, 0, 0, 0};
    uint8_t crc = 0;
    for (size_t i = 0; i < sizeof(raw); ++i) {
        crc ^= raw[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07)
                               : (uint8_t)(crc << 1);
        }
    }
    packet[0] = 0x80;
    packet[1] = 0x80;
    packet[2] = 0xf0;
    packet[3] = crc >> 4;
    packet[4] = crc & 0x0f;
    for (size_t i = 0; i < sizeof(raw); ++i) {
        packet[5 + 2 * i] = raw[i] >> 4;
        packet[6 + 2 * i] = raw[i] & 0x0f;
    }
    packet[23] = 0xf7;
    return true;
}

bool gp5_selection_valid(uint8_t group, uint8_t slot)
{
    return group < 16 && slot < 8;
}

bool gp5_current_preset(const struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE])
{
    if (presets == NULL || !gp5_selection_valid(presets->group, presets->slot)) {
        return false;
    }
    uint8_t entry = presets->map[presets->group * 8 + presets->slot];
    if ((entry & 0x80) == 0) {
        entry = presets->map[(entry & 0x0f) * 8 + ((entry >> 4) & 0x07)];
    }
    return (entry & 0x80) != 0 && gp5_packet(entry & 0x7f, packet);
}

static bool apply(struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE])
{
    uint8_t entry = presets->map[presets->group * 8 + presets->slot];
    if ((entry & 0x80) == 0) {
        presets->group = entry & 0x0f;
        presets->slot = (entry >> 4) & 0x07;
        entry = presets->map[presets->group * 8 + presets->slot];
    }
    return (entry & 0x80) != 0 && gp5_packet(entry & 0x7f, packet);
}

bool gp5_next_preset(struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE])
{
    presets->slot = (presets->slot + 1) % 8;
    return apply(presets, packet);
}

bool gp5_next_group(struct gp5_presets *presets, uint8_t packet[GP5_PACKET_SIZE])
{
    presets->slot = 0;
    presets->group = presets->group >= 12 ? 0 : (presets->group + 1) % 12;
    return apply(presets, packet);
}

bool gp5_extended_group(struct gp5_presets *presets, uint8_t group,
                        uint8_t packet[GP5_PACKET_SIZE])
{
    if (group >= 4) {
        return false;
    }
    presets->slot = 0;
    presets->group = 12 + group;
    return apply(presets, packet);
}

size_t gp5_handle_api(struct gp5_presets *presets, const uint8_t *request,
                      size_t length, uint8_t response[4 + GP5_MAP_SIZE],
                      gp5_save_fn save, void *context)
{
    response[0] = 1;
    response[1] = 0;
    response[2] = 0;
    response[3] = 1;
    size_t response_length = 4;
    if (request == NULL || length < 3) {
        return response_length;
    }
    response[1] = request[1];
    response[2] = request[2];
    if (request[0] != 1) {
        return response_length;
    }
    if (request[1] == 1 && length == 3) {
        memcpy(response + 4, presets->map, GP5_MAP_SIZE);
        response[3] = 0;
        return 4 + GP5_MAP_SIZE;
    }
    if (request[1] != 4 || length != 3 + GP5_MAP_SIZE) {
        return response_length;
    }
    if (!gp5_map_valid(request + 3, GP5_MAP_SIZE)) {
        response[3] = 2;
    } else if (save == NULL || !save(request + 3, GP5_MAP_SIZE, context)) {
        response[3] = 3;
    } else {
        memcpy(presets->map, request + 3, GP5_MAP_SIZE);
        presets->group = 0;
        presets->slot = 0;
        response[3] = 0;
    }
    return response_length;
}
