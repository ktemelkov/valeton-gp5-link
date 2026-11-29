#include "gp5_scan.h"

#include <string.h>

bool gp5_scan_is_proxy_name(const uint8_t *name, size_t length)
{
    static const char proxy_name[] = "GP5 Proxy";
    return name != NULL && length == sizeof(proxy_name) - 1U &&
           memcmp(name, proxy_name, length) == 0;
}

bool gp5_scan_match(struct gp5_scan_tracker *tracker,
                    const uint8_t address[GP5_SCAN_ADDRESS_SIZE],
                    uint32_t now_ms, bool scan_response, bool connectable,
                    bool has_proxy_name, bool has_other_complete_name,
                    bool has_midi_service)
{
    struct gp5_scan_entry *match = NULL;
    struct gp5_scan_entry *replacement = &tracker->entries[0];
    uint32_t oldest_age = 0U;

    for (unsigned i = 0; i < GP5_SCAN_RECENT_COUNT; ++i) {
        struct gp5_scan_entry *entry = &tracker->entries[i];
        uint32_t age = now_ms - entry->seen_ms;
        if (entry->valid && age > GP5_SCAN_CONNECTABLE_MAX_AGE_MS) {
            entry->valid = false;
        }
        if (entry->valid &&
            memcmp(entry->address, address, GP5_SCAN_ADDRESS_SIZE) == 0) {
            match = entry;
        }
        if (!entry->valid) {
            replacement = entry;
            oldest_age = UINT32_MAX;
        } else if (oldest_age != UINT32_MAX && age > oldest_age) {
            replacement = entry;
            oldest_age = age;
        }
    }

    if (has_other_complete_name) {
        if (match != NULL) {
            match->valid = false;
        }
        return false;
    }

    if (!scan_response) {
        if (!connectable) {
            if (match != NULL) {
                match->valid = false;
            }
            return false;
        }
        if (match == NULL) {
            match = replacement;
        }
        memcpy(match->address, address, GP5_SCAN_ADDRESS_SIZE);
        match->seen_ms = now_ms;
        match->valid = true;
        match->has_proxy_name = has_proxy_name;
        match->has_midi_service = has_midi_service;
        return match->has_proxy_name && match->has_midi_service;
    }

    if (match == NULL) {
        return false;
    }
    return (match->has_proxy_name || has_proxy_name) &&
           (match->has_midi_service || has_midi_service);
}
