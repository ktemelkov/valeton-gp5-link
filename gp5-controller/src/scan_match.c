#include "scan_match.h"

#include <string.h>

enum {
    AD_UUID128_SOME = 0x06,
    AD_UUID128_ALL = 0x07,
    AD_NAME_COMPLETE = 0x09,
};

static const char gp5_name[] = "GP-5 BLE Kalin";

bool gp5_scan_begin(struct gp5_scan_match *match, bool scan_response, bool connectable)
{
    if (scan_response) {
        return match->has_advertisement;
    }

    *match = (struct gp5_scan_match) {
        .has_advertisement = true,
        .connectable = connectable,
    };
    return true;
}

void gp5_scan_field(struct gp5_scan_match *match, uint8_t type, const uint8_t *data,
                    size_t length, const uint8_t midi_service[16])
{
    if (type == AD_NAME_COMPLETE && !match->name_seen) {
        match->name_seen = true;
        match->name = length == sizeof(gp5_name) - 1 &&
                      memcmp(data, gp5_name, sizeof(gp5_name) - 1) == 0;
    } else if (type == AD_UUID128_ALL || type == AD_UUID128_SOME) {
        for (size_t i = 0; i + 16 <= length; i += 16) {
            if (memcmp(data + i, midi_service, 16) == 0) {
                match->service = true;
            }
        }
    }
}

bool gp5_scan_matches(const struct gp5_scan_match *match)
{
    return match->has_advertisement && match->connectable && match->name && match->service;
}
