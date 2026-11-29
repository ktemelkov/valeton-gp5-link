#include "../src/scan_match.h"

#include <assert.h>
#include <stdio.h>

static const uint8_t midi_uuid[16] = {
    0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7,
    0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03,
};
static const uint8_t name[] = "GP-5 BLE Kalin";

static void add_name(struct gp5_scan_match *match, uint8_t type,
                     const uint8_t *value, size_t length)
{
    gp5_scan_field(match, type, value, length, midi_uuid);
}

static void add_service(struct gp5_scan_match *match)
{
    gp5_scan_field(match, 0x07, midi_uuid, sizeof(midi_uuid), midi_uuid);
}

int main(void)
{
    struct gp5_scan_match match = {0};
    assert(!gp5_scan_begin(&match, true, true));

    assert(gp5_scan_begin(&match, false, true));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    assert(!gp5_scan_matches(&match));
    assert(gp5_scan_begin(&match, true, false));
    add_service(&match);
    assert(gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, true));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    assert(!gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, true));
    add_service(&match);
    assert(!gp5_scan_matches(&match));
    assert(gp5_scan_begin(&match, true, false));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    assert(gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, false));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    add_service(&match);
    assert(!gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, true));
    add_name(&match, 0x08, name, sizeof(name) - 1);
    add_service(&match);
    assert(!gp5_scan_matches(&match));
    add_name(&match, 0x09, (const uint8_t *)"other", 5);
    add_name(&match, 0x09, name, sizeof(name) - 1);
    assert(!gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, true));
    add_name(&match, 0x09, (const uint8_t *)"other", 5);
    assert(gp5_scan_begin(&match, true, false));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    add_service(&match);
    assert(!gp5_scan_matches(&match));

    assert(gp5_scan_begin(&match, false, true));
    add_name(&match, 0x09, name, sizeof(name) - 1);
    gp5_scan_field(&match, 0x06, midi_uuid, sizeof(midi_uuid) - 1, midi_uuid);
    assert(!gp5_scan_matches(&match));
    gp5_scan_field(&match, 0x06, midi_uuid, sizeof(midi_uuid), midi_uuid);
    assert(gp5_scan_matches(&match));

    puts("PASS: BLE scan advertisement and response matching");
    return 0;
}
