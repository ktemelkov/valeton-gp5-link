#include "gp5_protocol.h"
#include "gp5_current_state.h"
#include "gp5_presentation.h"
#include "gp5_scan.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t test_crc8(const uint8_t *data, size_t length)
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

static size_t make_preset_response(uint8_t *frame, bool with_ble_prefix,
                                   uint8_t index)
{
    const uint8_t raw[7] = {0x01, 0x00, 0x04, 0x12, 0x43, index, 0};
    size_t start = with_ble_prefix ? 2U : 0U;
    if (with_ble_prefix) {
        frame[0] = 0x80;
        frame[1] = 0x80;
    }
    frame[start] = 0xf0;
    uint8_t crc = test_crc8(raw, sizeof(raw));
    frame[start + 1U] = crc >> 4;
    frame[start + 2U] = crc & 0x0fU;
    for (size_t i = 0; i < sizeof(raw); ++i) {
        frame[start + 3U + 2U * i] = raw[i] >> 4;
        frame[start + 4U + 2U * i] = raw[i] & 0x0fU;
    }
    frame[start + 17U] = 0xf7;
    return start + 18U;
}

static void encode_name(char *frame, unsigned slot, const char *name)
{
    size_t start = 23U + slot * 40U;
    for (unsigned i = 0; i < GP5_NAME_LENGTH; ++i) {
        uint8_t value = name[i] == '\0' ? 0U : (uint8_t)name[i];
        frame[start + i * 2U] = value >> 4;
        frame[start + i * 2U + 1U] = value & 0x0fU;
        if (value == 0U) {
            break;
        }
    }
}

static void make_name_block(uint8_t frame[GP5_NAME_FRAME_SIZE],
                            unsigned block_number)
{
    memset(frame, 0, GP5_NAME_FRAME_SIZE);
    frame[2] = 0xf0;
    frame[5] = 0x01;
    frame[6] = 0x05;
    frame[7] = (uint8_t)(block_number / 16U);
    frame[8] = (uint8_t)(block_number % 16U);
    for (unsigned slot = 0; slot < 5U; ++slot) {
        char name[GP5_NAME_LENGTH + 1U];
        (void)snprintf(name, sizeof(name), "P%02u", block_number * 5U + slot);
        encode_name((char *)frame, slot, name);
    }
    frame[211] = 0xf7;
}

static void test_query_packet(void)
{
    static const uint8_t expected[16] = {
        0x80, 0x80, 0xf0, 0x00, 0x07, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x02, 0x01, 0x02, 0x04, 0x03, 0xf7,
    };
    uint8_t actual[16];
    gp5_build_current_query(actual);
    assert(memcmp(actual, expected, sizeof(expected)) == 0);
}

static void test_preset_response_validation(void)
{
    static const uint8_t captured_response[] = {
        0x80, 0x80, 0xf0, 0x02, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
        0x04, 0x01, 0x02, 0x04, 0x03, 0x00, 0x00, 0x00, 0x00, 0xf7,
    };
    uint8_t frame[24];
    uint8_t index = 0xff;
    assert(gp5_parse_preset_response(captured_response,
                                     sizeof(captured_response), &index));
    assert(index == 0U);
    size_t length = make_preset_response(frame, true, 99U);
    assert(gp5_parse_preset_response(frame, length, &index));
    assert(index == 99U);

    length = make_preset_response(frame, false, 0U);
    assert(gp5_parse_preset_response(frame, length, &index));
    assert(index == 0U);

    frame[14] = 0x10;
    assert(!gp5_parse_preset_response(frame, length, &index));

    length = make_preset_response(frame, true, 20U);
    frame[4] ^= 0x01U;
    assert(!gp5_parse_preset_response(frame, length, &index));

    length = make_preset_response(frame, true, 100U);
    assert(!gp5_parse_preset_response(frame, length, &index));

    length = make_preset_response(frame, true, 3U);
    frame[13] = 0x05;
    assert(!gp5_parse_preset_response(frame, length, &index));

    length = make_preset_response(frame, true, 3U);
    assert(!gp5_parse_preset_response(frame, length - 1U, &index));
}

static void test_captured_preset_change_and_command_echo(void)
{
    const uint8_t change[] = {
        0x80, 0x80, 0xf0, 0x04, 0x0f, 0x00, 0x01, 0x00, 0x00, 0x00,
        0x06, 0x01, 0x02, 0x04, 0x03, 0x00, 0x04, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0xf7,
    };
    uint8_t echo[] = {
        0x80, 0x80, 0x80, 0x80, 0xf0, 0x07, 0x0a, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x06, 0x01, 0x01, 0x04, 0x03, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0xf7,
    };
    uint8_t index = 0xffU;
    assert(gp5_parse_preset_response(change, sizeof(change), &index));
    assert(index == 4U);
    assert(!gp5_is_preset_command_echo(change, sizeof(change)));
    assert(gp5_is_preset_command_echo(echo, sizeof(echo)));
    assert(!gp5_parse_preset_response(echo, sizeof(echo), &index));
    echo[18] ^= 1U;
    assert(!gp5_is_preset_command_echo(echo, sizeof(echo)));
    assert(!gp5_is_preset_command_echo(echo, sizeof(echo) - 1U));
}

static void test_name_frame_bounds_and_nul(void)
{
    uint8_t frame[GP5_NAME_FRAME_SIZE];
    struct gp5_name_block block;
    make_name_block(frame, 19U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_BLOCK);
    assert(block.first_index == 95U);
    assert(strcmp(block.names[0], "P95") == 0);

    make_name_block(frame, 20U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_INVALID);

    make_name_block(frame, 0U);
    frame[23] = 0x10;
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_INVALID);

    make_name_block(frame, 0U);
    memset(frame + 23, 0, 20U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_BLOCK);
    assert(block.names[0][0] == '\0');

    assert(gp5_decode_name_frame(frame, sizeof(frame) - 1U, &block) ==
           GP5_NAME_FRAME_INVALID);
}

static void test_name_collector_order_duplicates_and_missing(void)
{
    struct gp5_name_collector collector = {0};
    struct gp5_name_block block;
    uint8_t frame[GP5_NAME_FRAME_SIZE];
    uint8_t missing[(GP5_NAME_COUNT + 7U) / 8U];

    make_name_block(frame, 1U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_BLOCK);
    assert(gp5_name_collector_add(&collector, &block));
    assert(collector.count == 5U);

    assert(gp5_name_collector_add(&collector, &block));
    assert(collector.count == 5U);

    make_name_block(frame, 0U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_BLOCK);
    assert(gp5_name_collector_add(&collector, &block));
    assert(collector.count == 10U);

    gp5_name_collector_missing(&collector, missing);
    assert((missing[0] & 0x1fU) == 0U);
    assert(missing[0] == 0U);
    assert((missing[1] & 0x03U) == 0U);
    assert((missing[1] & 0x0cU) == 0x0cU);
    assert(!gp5_name_collector_complete(&collector));

    make_name_block(frame, 1U);
    assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
           GP5_NAME_FRAME_BLOCK);
    block.names[0][0] = 'X';
    assert(!gp5_name_collector_add(&collector, &block));

    for (unsigned block_number = 2U; block_number < 20U; ++block_number) {
        make_name_block(frame, block_number);
        assert(gp5_decode_name_frame(frame, sizeof(frame), &block) ==
               GP5_NAME_FRAME_BLOCK);
        assert(gp5_name_collector_add(&collector, &block));
    }
    assert(gp5_name_collector_complete(&collector));
    assert(collector.count == 100U);
}

static void test_name_end_marker(void)
{
    uint8_t frame[16] = {0};
    frame[2] = 0xf0;
    frame[5] = 0x01;
    frame[6] = 0x05;
    frame[7] = 0x01;
    frame[8] = 0x04;
    frame[15] = 0xf7;
    assert(gp5_decode_name_frame(frame, sizeof(frame), NULL) ==
           GP5_NAME_FRAME_END);
    frame[8] = 0x03;
    assert(gp5_decode_name_frame(frame, sizeof(frame), NULL) ==
           GP5_NAME_FRAME_INVALID);
}

static void test_diagnostic_parser(void)
{
    static const uint8_t report[] =
        "phase=ready\n"
        "linked=1 ready=1 boot_to_ready_ms=20 wake_mask=0x0\n"
        "security=0 key_size=0 mtu=256\n"
        "value_handle=0x0010 ccc_handle=0x0011\n"
        "sent=1 received=2\n"
        "last_error=0 disconnect=0x00\n"
        "failure_phase=offline range=0x0000-0x0000\n";
    struct gp5_diagnostic diagnostic;
    assert(gp5_parse_diagnostic(report, sizeof(report) - 1U, &diagnostic));
    assert(diagnostic.linked && diagnostic.ready && diagnostic.mtu == 256U);

    assert(!gp5_parse_diagnostic(report, sizeof(report) - 8U, &diagnostic));

    static const uint8_t inconsistent[] =
        "phase=ready\n"
        "linked=0 ready=1 boot_to_ready_ms=20\n"
        "security=0 key_size=0 mtu=0\n"
        "value_handle=0x0010 ccc_handle=0x0011\n"
        "sent=1 received=2\n"
        "last_error=0 disconnect=0x00\n"
        "failure_phase=offline range=0x0000-0x0000\n";
    assert(!gp5_parse_diagnostic(inconsistent, sizeof(inconsistent) - 1U,
                                 &diagnostic));

    static const uint8_t offline[] =
        "phase=offline\n"
        "linked=0 ready=0 boot_to_ready_ms=-1 wake_mask=0x0\n"
        "security=0 key_size=0 mtu=0\n"
        "value_handle=0x0000 ccc_handle=0x0000\n"
        "sent=0 received=0\n"
        "last_error=0 disconnect=0x00\n"
        "failure_phase=offline range=0x0000-0x0000\n";
    assert(gp5_parse_diagnostic(offline, sizeof(offline) - 1U, &diagnostic));
    assert(!diagnostic.linked && !diagnostic.ready && diagnostic.mtu == 0U);
}

static void test_name_sanitization(void)
{
    const char source[] = {'A', '\n', (char)0xff, 'Z', '\0'};
    char sanitized[GP5_NAME_LENGTH + 1U];
    gp5_sanitize_name(source, sanitized);
    assert(strcmp(sanitized, "A??Z") == 0);
}

static void test_current_state_readiness_and_generation(void)
{
    struct gp5_current_state state;
    bool became_ready;
    gp5_current_state_init(&state, 17U);

    assert(gp5_current_state_preset_response(&state, 17U, 42U));
    assert(state.pending_index_known);
    assert(!state.current_index_known);

    assert(gp5_current_state_diagnostics(&state, 17U, true, true, true,
                                         &became_ready));
    assert(became_ready);
    assert(state.pedal_ready && state.current_index_known);
    assert(state.current_index == 42U);
    assert(!state.pending_index_known);

    assert(gp5_current_state_diagnostics(&state, 17U, true, false, false,
                                         &became_ready));
    assert(!state.pedal_ready && !state.current_index_known);
    assert(!gp5_current_state_preset_response(&state, 17U, 43U));

    assert(gp5_current_state_diagnostics(&state, 17U, true, true, true,
                                         &became_ready));
    assert(became_ready && !state.current_index_known);
    assert(!gp5_current_state_preset_response(&state, 16U, 44U));
    assert(gp5_current_state_preset_response(&state, 17U, 99U));
    assert(state.current_index_known && state.current_index == 99U);
    assert(!gp5_current_state_preset_response(&state, 17U, 100U));

    assert(gp5_current_state_diagnostics(&state, 17U, false, false, false,
                                         &became_ready));
    assert(!state.diagnostics_known && !state.current_index_known);
    assert(gp5_current_state_preset_response(&state, 17U, 45U));
    assert(state.pending_index_known);
    gp5_current_state_init(&state, 18U);
    assert(!gp5_current_state_preset_response(&state, 17U, 46U));
}

static void test_bounded_retry_deadlines(void)
{
    assert(gp5_retry_decide(499U, 500U, 1U, 3U) == GP5_RETRY_WAIT);
    assert(gp5_retry_decide(500U, 500U, 1U, 3U) == GP5_RETRY_NOW);
    assert(gp5_retry_decide(1000U, 500U, 3U, 3U) ==
           GP5_RETRY_EXHAUSTED);
    assert(gp5_retry_decide(3U, UINT32_MAX - 2U, 1U, 3U) ==
           GP5_RETRY_NOW);
}

static void test_scan_response_matching(void)
{
    struct gp5_scan_tracker tracker = {0};
    const uint8_t proxy[GP5_SCAN_ADDRESS_SIZE] = {1, 2, 3, 4, 5, 6, 7};
    const uint8_t other[GP5_SCAN_ADDRESS_SIZE] = {0, 2, 3, 4, 5, 6, 7};
    const uint8_t pedal[GP5_SCAN_ADDRESS_SIZE] = {1, 9, 3, 4, 5, 6, 7};
    const uint8_t proxy_name[] = "GP5 Proxy";
    assert(gp5_scan_is_proxy_name(proxy_name, sizeof(proxy_name) - 1U));
    assert(!gp5_scan_is_proxy_name(proxy_name, sizeof(proxy_name) - 2U));
    assert(!gp5_scan_is_proxy_name((const uint8_t *)"GP5 Proxy 2", 11U));
    assert(!gp5_scan_is_proxy_name((const uint8_t *)"gp5 Proxy", 9U));
    assert(!gp5_scan_is_proxy_name(NULL, 9U));

    /* A MIDI pedal alone is not a candidate, even over repeated reports. */
    assert(!gp5_scan_match(&tracker, pedal, 100U, false, true, false, true, true));
    assert(!gp5_scan_match(&tracker, pedal, 101U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, pedal, 102U, false, true, false, false, true));
    assert(!gp5_scan_match(&tracker, pedal, 103U, true, false, false, false, true));

    /* The proxy name and MIDI service may appear in separate reports. */
    assert(!gp5_scan_match(&tracker, proxy, 104U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 105U, false, true, true, false, false));
    assert(!gp5_scan_match(&tracker, other, 106U, true, false, false, false, true));
    assert(gp5_scan_match(&tracker, proxy, 107U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 108U, true, false, false, true, true));
    assert(!gp5_scan_match(&tracker, proxy, 109U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 110U, false, true, false, false, true));
    assert(gp5_scan_match(&tracker, proxy, 111U, true, false, true, false, false));
    assert(gp5_scan_match(&tracker, proxy, 112U, false, true, true, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 113U, false, false, true, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 114U, true, true, true, false, true));

    assert(!gp5_scan_match(&tracker, proxy, 200U, false, true, true, false, false));
    assert(gp5_scan_match(&tracker, proxy, 2200U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 2201U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, UINT32_MAX - 100U,
                           false, true, true, false, false));
    assert(gp5_scan_match(&tracker, proxy, 50U, true, false, false, false, true));
    assert(!gp5_scan_match(&tracker, proxy, 2000U, true, false, false, false, true));

    /* A newer advertisement replaces, rather than extends, old evidence. */
    assert(!gp5_scan_match(&tracker, proxy, 3000U, false, true, true, false, false));
    assert(!gp5_scan_match(&tracker, proxy, 3001U, false, true, false, false, false));
    assert(!gp5_scan_match(&tracker, proxy, 3002U, true, false, false, false, true));

    struct gp5_scan_tracker full = {0};
    uint8_t address[GP5_SCAN_ADDRESS_SIZE] = {0};
    for (unsigned i = 0; i <= GP5_SCAN_RECENT_COUNT; ++i) {
        address[1] = (uint8_t)i;
        assert(!gp5_scan_match(&full, address, i, false, true, true, false, false));
    }
    address[1] = 0U;
    assert(!gp5_scan_match(&full, address, 20U, true, false, false, false, true));
    address[1] = GP5_SCAN_RECENT_COUNT;
    assert(gp5_scan_match(&full, address, 20U, true, false, false, false, true));
}

static void test_presentation_modes(void)
{
    assert(gp5_presentation_select(false, false, false, 0U, 0U) ==
           GP5_PRESENT_STATUS);
    assert(gp5_presentation_select(false, true, true, 0U, 0U) ==
           GP5_PRESENT_STATUS);
    assert(gp5_presentation_select(true, true, false, 0U, 0U) ==
           GP5_PRESENT_NAME);
    assert(gp5_presentation_select(true, false, false, 0U, 0U) ==
           GP5_PRESENT_STATUS);
    assert(gp5_presentation_select(true, false, true, 499U, 100U) ==
           GP5_PRESENT_DOTS);
    assert(gp5_presentation_select(true, false, true, 500U, 100U) ==
           GP5_PRESENT_BLANK);
    assert(gp5_presentation_select(true, false, true, 900U, 100U) ==
           GP5_PRESENT_DOTS);
    assert(gp5_presentation_select(true, true, false, 500U, 100U) ==
           GP5_PRESENT_NAME);
    assert(gp5_presentation_select(true, false, true, 300U,
                                   UINT32_MAX - 100U) == GP5_PRESENT_BLANK);
}

int main(void)
{
    test_query_packet();
    test_preset_response_validation();
    test_captured_preset_change_and_command_echo();
    test_name_frame_bounds_and_nul();
    test_name_collector_order_duplicates_and_missing();
    test_name_end_marker();
    test_diagnostic_parser();
    test_name_sanitization();
    test_current_state_readiness_and_generation();
    test_bounded_retry_deadlines();
    test_scan_response_matching();
    test_presentation_modes();
    puts("GP-5 protocol tests passed");
    return 0;
}
