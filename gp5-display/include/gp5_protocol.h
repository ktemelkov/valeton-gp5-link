#ifndef GP5_PROTOCOL_H
#define GP5_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GP5_NAME_COUNT 100U
#define GP5_NAME_LENGTH 10U
#define GP5_NAME_FRAME_SIZE 212U
#define GP5_DIAGNOSTIC_MAX_SIZE 320U

struct gp5_name_block {
    uint8_t first_index;
    char names[5][GP5_NAME_LENGTH + 1U];
};

struct gp5_name_collector {
    char names[GP5_NAME_COUNT][GP5_NAME_LENGTH + 1U];
    uint8_t received[(GP5_NAME_COUNT + 7U) / 8U];
    uint8_t count;
};

struct gp5_diagnostic {
    bool linked;
    bool ready;
    uint16_t mtu;
};

enum gp5_name_frame_type {
    GP5_NAME_FRAME_INVALID = 0,
    GP5_NAME_FRAME_BLOCK,
    GP5_NAME_FRAME_END,
};

void gp5_build_current_query(uint8_t packet[16]);
bool gp5_parse_preset_response(const uint8_t *frame, size_t length, uint8_t *index);
bool gp5_is_preset_command_echo(const uint8_t *frame, size_t length);
enum gp5_name_frame_type gp5_decode_name_frame(
    const uint8_t *frame, size_t length, struct gp5_name_block *block);
bool gp5_name_collector_add(struct gp5_name_collector *collector,
                            const struct gp5_name_block *block);
bool gp5_name_collector_complete(const struct gp5_name_collector *collector);
void gp5_name_collector_missing(const struct gp5_name_collector *collector,
                                uint8_t missing[(GP5_NAME_COUNT + 7U) / 8U]);
bool gp5_parse_diagnostic(const uint8_t *data, size_t length,
                          struct gp5_diagnostic *diagnostic);
void gp5_sanitize_name(const char *source, char destination[GP5_NAME_LENGTH + 1U]);

#endif
