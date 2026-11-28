#include "../src/preset.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool save_result;
static uint8_t saved[GP5_MAP_SIZE];

static bool save_map(const uint8_t *map, size_t length, void *context)
{
    (void)context;
    assert(length == sizeof(saved));
    if (save_result) {
        memcpy(saved, map, length);
    }
    return save_result;
}

int main(void)
{
    struct gp5_presets presets;
    uint8_t packet[GP5_PACKET_SIZE];
    uint8_t expected[] = {0x80, 0x80, 0xf0, 0x07, 0x0a, 0x00, 0x01, 0x00,
                          0x00, 0x00, 0x06, 0x01, 0x01, 0x04, 0x03, 0x00,
                          0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf7};
    gp5_presets_init(&presets);
    assert(gp5_current_preset(&presets, packet));
    uint8_t initial[GP5_PACKET_SIZE];
    assert(gp5_packet(0, initial));
    assert(memcmp(packet, initial, sizeof(initial)) == 0);
    assert(gp5_next_preset(&presets, packet));
    assert(memcmp(packet, expected, sizeof(expected)) == 0);
    assert(gp5_next_preset(&presets, packet));
    assert(presets.group == 0 && presets.slot == 0);
    assert(gp5_next_group(&presets, packet));
    assert(presets.group == 1 && presets.slot == 0);
    assert(gp5_extended_group(&presets, 0, packet));
    assert(presets.group == 12 && presets.slot == 0);
    assert(gp5_next_group(&presets, packet));
    assert(presets.group == 0 && presets.slot == 0);
    assert(!gp5_packet(100, packet));
    presets.group = 0;
    presets.slot = 2;
    presets.map[2] = 0x01;
    presets.map[8] = 0x84;
    assert(gp5_current_preset(&presets, packet));
    assert(presets.group == 0 && presets.slot == 2);
    assert(gp5_packet(4, initial));
    assert(memcmp(packet, initial, sizeof(initial)) == 0);
    presets.group = 16;
    assert(!gp5_current_preset(&presets, packet));
    presets.group = 0;
    presets.slot = 8;
    assert(!gp5_current_preset(&presets, packet));
    presets.slot = 2;
    presets.map[8] = 0;
    assert(!gp5_current_preset(&presets, packet));
    gp5_presets_init(&presets);

    uint8_t response[4 + GP5_MAP_SIZE];
    uint8_t request[3 + GP5_MAP_SIZE] = {1, 4, 0xff};
    memcpy(request + 3, presets.map, GP5_MAP_SIZE);
    request[3] = 0xff;
    assert(gp5_handle_api(&presets, request, sizeof(request), response,
                          save_map, NULL) == 4);
    assert(response[2] == 0xff && response[3] == 2);
    assert(presets.map[0] == 0x80);
    request[3] = 0xe3;
    save_result = false;
    gp5_handle_api(&presets, request, sizeof(request), response, save_map, NULL);
    assert(response[3] == 3 && presets.map[0] == 0x80);
    save_result = true;
    gp5_handle_api(&presets, request, sizeof(request), response, save_map, NULL);
    assert(response[3] == 0 && presets.map[0] == 0xe3);
    assert(memcmp(saved, presets.map, GP5_MAP_SIZE) == 0);
    assert(presets.group == 0 && presets.slot == 0);
    const uint8_t read[] = {1, 1, 0x80};
    assert(gp5_handle_api(&presets, read, sizeof(read), response,
                          save_map, NULL) == sizeof(response));
    assert(response[2] == 0x80 && response[3] == 0);
    assert(memcmp(response + 4, saved, sizeof(saved)) == 0);

    memset(presets.map, 0, sizeof(presets.map));
    presets.map[1] = 0x10;
    assert(!gp5_next_preset(&presets, packet));
    assert(presets.group == 0 && presets.slot == 1);
    puts("PASS: preset navigation, packets, and configuration protocol");
    return 0;
}
