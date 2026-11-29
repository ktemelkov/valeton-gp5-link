#include "gp5_protocol.h"

#include <string.h>

#define NAME_HEADER_OFFSET 5U
#define NAME_BLOCK_OFFSET 7U
#define NAME_DATA_OFFSET 23U
#define NAME_SLOT_STRIDE 40U
#define NAME_END_FRAME_SIZE 16U
#define PRESET_QUERY_RESPONSE_RAW_SIZE 7U
#define PRESET_CHANGE_RAW_SIZE 9U

static const uint8_t current_query[16] = {
    0x80, 0x80, 0xf0, 0x00, 0x07, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x02, 0x01, 0x02, 0x04, 0x03, 0xf7,
};

static uint8_t crc8(const uint8_t *data, size_t length)
{
    uint8_t crc = 0;

    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) != 0U
                      ? (uint8_t)((crc << 1) ^ 0x07U)
                      : (uint8_t)(crc << 1);
        }
    }

    return crc;
}

static bool is_nibble(uint8_t value)
{
    return value <= 0x0fU;
}

static bool parse_decimal_field(const uint8_t *line, size_t length,
                                const char *key, unsigned *value)
{
    const size_t key_length = strlen(key);
    size_t position = 0;

    while (position < length) {
        while (position < length && (line[position] == ' ' || line[position] == '\t')) {
            ++position;
        }
        size_t token_start = position;
        while (position < length && line[position] != ' ' && line[position] != '\t') {
            ++position;
        }
        size_t token_length = position - token_start;
        if (token_length <= key_length + 1U ||
            line[token_start + key_length] != '=' ||
            memcmp(line + token_start, key, key_length) != 0) {
            continue;
        }

        unsigned parsed = 0;
        for (size_t i = key_length + 1U; i < token_length; ++i) {
            uint8_t character = line[token_start + i];
            if (character < '0' || character > '9') {
                return false;
            }
            unsigned digit = (unsigned)(character - '0');
            if (parsed > (UINT16_MAX - digit) / 10U) {
                return false;
            }
            parsed = parsed * 10U + digit;
        }
        *value = parsed;
        return true;
    }

    return false;
}

static bool line_has_prefix(const uint8_t *line, size_t length, const char *prefix)
{
    size_t prefix_length = strlen(prefix);
    return length > prefix_length &&
           memcmp(line, prefix, prefix_length) == 0;
}

static bool read_required_line(const uint8_t *data, size_t length, size_t *offset,
                               const uint8_t **line, size_t *line_length)
{
    if (*offset >= length) {
        return false;
    }

    size_t start = *offset;
    while (*offset < length && data[*offset] != '\n') {
        ++*offset;
    }
    if (*offset >= length || *offset == start) {
        return false;
    }

    *line = data + start;
    *line_length = *offset - start;
    ++*offset;
    return true;
}

void gp5_build_current_query(uint8_t packet[16])
{
    if (packet != NULL) {
        memcpy(packet, current_query, sizeof(current_query));
    }
}

static bool decode_preset_packet(const uint8_t *frame, size_t length,
                                 size_t start, uint8_t *raw, size_t raw_size)
{
    if (frame == NULL || length != start + 4U + raw_size * 2U ||
        frame[start] != 0xf0U || frame[length - 1U] != 0xf7U) {
        return false;
    }

    for (size_t i = start + 1U; i < length - 1U; ++i) {
        if (!is_nibble(frame[i])) {
            return false;
        }
    }

    for (size_t i = 0; i < raw_size; ++i) {
        raw[i] = (uint8_t)((frame[start + 3U + 2U * i] << 4) |
                           frame[start + 4U + 2U * i]);
    }

    uint8_t received_crc = (uint8_t)((frame[start + 1U] << 4) |
                                     frame[start + 2U]);
    return crc8(raw, raw_size) == received_crc && raw[0] == 0x01U &&
           raw[1] == 0x00U && raw[4] == 0x43U && raw[5] < GP5_NAME_COUNT &&
           raw[6] == 0U;
}

bool gp5_parse_preset_response(const uint8_t *frame, size_t length, uint8_t *index)
{
    if (frame == NULL || index == NULL) {
        return false;
    }

    size_t start;
    if (length >= 1U && frame[0] == 0xf0U) {
        start = 0;
    } else if (length >= 3U && frame[0] == 0x80U && frame[1] == 0x80U &&
               frame[2] == 0xf0U) {
        start = 2;
    } else {
        return false;
    }

    uint8_t raw[PRESET_CHANGE_RAW_SIZE];
    bool query_response =
        decode_preset_packet(frame, length, start, raw,
                             PRESET_QUERY_RESPONSE_RAW_SIZE) &&
        raw[2] == 0x04U && raw[3] == 0x12U;
    bool change_response = !query_response &&
        decode_preset_packet(frame, length, start, raw,
                             PRESET_CHANGE_RAW_SIZE) &&
        raw[2] == 0x06U && raw[3] == 0x12U &&
        raw[7] == 0U && raw[8] == 0U;
    if (!query_response && !change_response) {
        return false;
    }

    *index = raw[5];
    return true;
}

bool gp5_is_preset_command_echo(const uint8_t *frame, size_t length)
{
    if (frame == NULL || length < 4U ||
        frame[0] != 0x80U || frame[1] != 0x80U ||
        frame[2] != 0x80U || frame[3] != 0x80U) {
        return false;
    }

    uint8_t raw[PRESET_CHANGE_RAW_SIZE];
    return decode_preset_packet(frame, length, 4U, raw, sizeof(raw)) &&
           raw[2] == 0x06U && raw[3] == 0x11U &&
           raw[7] == 0U && raw[8] == 0U;
}

enum gp5_name_frame_type gp5_decode_name_frame(
    const uint8_t *frame, size_t length, struct gp5_name_block *block)
{
    if (frame == NULL || length < 3U || frame[2] != 0xf0U) {
        return GP5_NAME_FRAME_INVALID;
    }

    if (length == NAME_END_FRAME_SIZE) {
        if (frame[5] == 0x01U && frame[6] == 0x05U &&
            frame[7] == 0x01U && frame[8] == 0x04U &&
            frame[15] == 0xf7U) {
            return GP5_NAME_FRAME_END;
        }
        return GP5_NAME_FRAME_INVALID;
    }

    if (length != GP5_NAME_FRAME_SIZE || block == NULL ||
        frame[NAME_HEADER_OFFSET] != 0x01U ||
        frame[NAME_HEADER_OFFSET + 1U] != 0x05U ||
        frame[GP5_NAME_FRAME_SIZE - 1U] != 0xf7U ||
        !is_nibble(frame[NAME_BLOCK_OFFSET]) ||
        !is_nibble(frame[NAME_BLOCK_OFFSET + 1U])) {
        return GP5_NAME_FRAME_INVALID;
    }

    unsigned block_number = (unsigned)frame[NAME_BLOCK_OFFSET] * 16U +
                            frame[NAME_BLOCK_OFFSET + 1U];
    unsigned first_index = block_number * 5U;
    if (first_index > 95U) {
        return GP5_NAME_FRAME_INVALID;
    }

    struct gp5_name_block decoded = { .first_index = (uint8_t)first_index };
    for (unsigned slot = 0; slot < 5U; ++slot) {
        size_t encoded = NAME_DATA_OFFSET + slot * NAME_SLOT_STRIDE;
        for (unsigned character = 0; character < GP5_NAME_LENGTH; ++character) {
            uint8_t high = frame[encoded + character * 2U];
            uint8_t low = frame[encoded + character * 2U + 1U];
            if (!is_nibble(high) || !is_nibble(low)) {
                return GP5_NAME_FRAME_INVALID;
            }
            char value = (char)((high << 4) | low);
            if (value == '\0') {
                break;
            }
            decoded.names[slot][character] = value;
        }
        decoded.names[slot][GP5_NAME_LENGTH] = '\0';
        size_t end = strlen(decoded.names[slot]);
        while (end > 0U && decoded.names[slot][end - 1U] == ' ') {
            decoded.names[slot][--end] = '\0';
        }
    }

    *block = decoded;
    return GP5_NAME_FRAME_BLOCK;
}

bool gp5_name_collector_add(struct gp5_name_collector *collector,
                            const struct gp5_name_block *block)
{
    if (collector == NULL || block == NULL || block->first_index > 95U ||
        (block->first_index % 5U) != 0U) {
        return false;
    }

    for (unsigned slot = 0; slot < 5U; ++slot) {
        unsigned index = (unsigned)block->first_index + slot;
        if (memchr(block->names[slot], '\0', GP5_NAME_LENGTH + 1U) == NULL) {
            return false;
        }
        uint8_t mask = (uint8_t)(1U << (index % 8U));
        uint8_t byte = collector->received[index / 8U];

        if ((byte & mask) != 0U &&
            strncmp(collector->names[index], block->names[slot],
                    GP5_NAME_LENGTH + 1U) != 0) {
            return false;
        }
    }

    for (unsigned slot = 0; slot < 5U; ++slot) {
        unsigned index = (unsigned)block->first_index + slot;
        uint8_t mask = (uint8_t)(1U << (index % 8U));
        uint8_t *byte = &collector->received[index / 8U];

        if ((*byte & mask) != 0U) {
            continue;
        }

        memcpy(collector->names[index], block->names[slot], GP5_NAME_LENGTH);
        collector->names[index][GP5_NAME_LENGTH] = '\0';
        *byte |= mask;
        ++collector->count;
    }

    return true;
}

bool gp5_name_collector_complete(const struct gp5_name_collector *collector)
{
    return collector != NULL && collector->count == GP5_NAME_COUNT;
}

void gp5_name_collector_missing(const struct gp5_name_collector *collector,
                                uint8_t missing[(GP5_NAME_COUNT + 7U) / 8U])
{
    if (missing == NULL) {
        return;
    }

    for (size_t i = 0; i < (GP5_NAME_COUNT + 7U) / 8U; ++i) {
        missing[i] = collector == NULL ? 0xffU : (uint8_t)~collector->received[i];
    }
    missing[(GP5_NAME_COUNT - 1U) / 8U] &= 0x0fU;
}

bool gp5_parse_diagnostic(const uint8_t *data, size_t length,
                          struct gp5_diagnostic *diagnostic)
{
    if (data == NULL || diagnostic == NULL || length == 0U ||
        length > GP5_DIAGNOSTIC_MAX_SIZE) {
        return false;
    }

    const uint8_t *line;
    size_t line_length;
    size_t offset = 0;
    if (!read_required_line(data, length, &offset, &line, &line_length) ||
        !line_has_prefix(line, line_length, "phase=")) {
        return false;
    }

    unsigned linked;
    unsigned ready;
    if (!read_required_line(data, length, &offset, &line, &line_length) ||
        !parse_decimal_field(line, line_length, "linked", &linked) ||
        !parse_decimal_field(line, line_length, "ready", &ready) ||
        linked > 1U || ready > 1U || ready > linked) {
        return false;
    }
    unsigned mtu;
    unsigned security;
    unsigned key_size;
    if (!read_required_line(data, length, &offset, &line, &line_length) ||
        !parse_decimal_field(line, line_length, "security", &security) ||
        !parse_decimal_field(line, line_length, "key_size", &key_size) ||
        !parse_decimal_field(line, line_length, "mtu", &mtu) ||
        security > 4U || key_size > 16U || mtu > 517U ||
        (linked == 0U && mtu != 0U)) {
        return false;
    }

    bool complete_report = false;
    while (offset < length) {
        if (!read_required_line(data, length, &offset, &line, &line_length)) {
            return false;
        }
        if (line_has_prefix(line, line_length, "failure_phase=")) {
            complete_report = true;
        }
    }
    if (!complete_report || data[length - 1U] != '\n') {
        return false;
    }

    diagnostic->linked = linked != 0U;
    diagnostic->ready = ready != 0U;
    diagnostic->mtu = (uint16_t)mtu;
    return true;
}

void gp5_sanitize_name(const char *source, char destination[GP5_NAME_LENGTH + 1U])
{
    if (destination == NULL) {
        return;
    }
    if (source == NULL) {
        destination[0] = '\0';
        return;
    }

    size_t i = 0;
    for (; i < GP5_NAME_LENGTH && source[i] != '\0'; ++i) {
        unsigned char character = (unsigned char)source[i];
        destination[i] = character >= 0x20U && character <= 0x7eU
                             ? (char)character
                             : '?';
    }
    destination[i] = '\0';
}
