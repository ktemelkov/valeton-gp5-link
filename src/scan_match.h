#ifndef GP5_SCAN_MATCH_H
#define GP5_SCAN_MATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct gp5_scan_match {
    bool has_advertisement;
    bool connectable;
    bool name_seen;
    bool name;
    bool service;
};

bool gp5_scan_begin(struct gp5_scan_match *match, bool scan_response, bool connectable);
void gp5_scan_field(struct gp5_scan_match *match, uint8_t type, const uint8_t *data,
                    size_t length, const uint8_t midi_service[16]);
bool gp5_scan_matches(const struct gp5_scan_match *match);

#endif
