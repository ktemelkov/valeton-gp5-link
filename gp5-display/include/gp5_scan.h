#ifndef GP5_SCAN_H
#define GP5_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GP5_SCAN_ADDRESS_SIZE 7U
#define GP5_SCAN_RECENT_COUNT 16U
#define GP5_SCAN_CONNECTABLE_MAX_AGE_MS 2000U

struct gp5_scan_entry {
    uint8_t address[GP5_SCAN_ADDRESS_SIZE];
    uint32_t seen_ms;
    bool valid;
    bool has_proxy_name;
    bool has_midi_service;
};

struct gp5_scan_tracker {
    struct gp5_scan_entry entries[GP5_SCAN_RECENT_COUNT];
};

bool gp5_scan_is_proxy_name(const uint8_t *name, size_t length);
bool gp5_scan_match(struct gp5_scan_tracker *tracker,
                    const uint8_t address[GP5_SCAN_ADDRESS_SIZE],
                    uint32_t now_ms, bool scan_response, bool connectable,
                    bool has_proxy_name, bool has_other_complete_name,
                    bool has_midi_service);

#endif
