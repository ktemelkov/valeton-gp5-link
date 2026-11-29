#include "gp5_current_state.h"
#include "gp5_protocol.h"
#include "gp5_presentation.h"
#include "gp5_scan.h"
#include "gp5_screen.h"

#include <errno.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

LOG_MODULE_REGISTER(gp5_oled, LOG_LEVEL_INF);

#ifndef GP5_PROXY_ADDRESS
#define GP5_PROXY_ADDRESS ""
#endif

#ifndef GP5_PROXY_ADDRESS_TYPE
#define GP5_PROXY_ADDRESS_TYPE "public"
#endif

#define MIDI_SERVICE_UUID BT_UUID_128_ENCODE(0x03b80e5a, 0xede8, 0x4b33, 0xa751, 0x6ce34ec4c700)
#define MIDI_CHARACTERISTIC_UUID BT_UUID_128_ENCODE(0x7772e5db, 0x3868, 0x4112, 0xa1a9, 0xf2669d106bf3)
#define DIAGNOSTIC_SERVICE_UUID BT_UUID_128_ENCODE(0x9c7b1000, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)
#define DIAGNOSTIC_CHARACTERISTIC_UUID BT_UUID_128_ENCODE(0x9c7b1002, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)

#define APP_EVENT_COUNT 32U
#define MAX_SCAN_CANDIDATES 8U
#define PROXY_SCAN_SETTLE_MS 1500U
#define APP_MIDI_MAX_SIZE GP5_NAME_FRAME_SIZE
#define DIAGNOSTIC_POLL_MS 2000U
#define QUERY_TIMEOUT_MS 500U
#define QUERY_MAX_ATTEMPTS 3U
#define PRESET_REFRESH_DELAY_MS 250U
#define NAME_TRANSFER_TIMEOUT_MS 12000U
#define NAME_TRANSFER_MAX_ATTEMPTS 3U
#define NAME_REQUEST_GAP_MS 100U
#define MAX_ATT_MTU_FOR_NAMES 215U

static const struct bt_uuid_128 midi_service_uuid =
    BT_UUID_INIT_128(MIDI_SERVICE_UUID);
static const struct bt_uuid_128 midi_characteristic_uuid =
    BT_UUID_INIT_128(MIDI_CHARACTERISTIC_UUID);
static const struct bt_uuid_128 diagnostic_service_uuid =
    BT_UUID_INIT_128(DIAGNOSTIC_SERVICE_UUID);
static const struct bt_uuid_128 diagnostic_characteristic_uuid =
    BT_UUID_INIT_128(DIAGNOSTIC_CHARACTERISTIC_UUID);
static const struct bt_uuid_16 ccc_uuid = BT_UUID_INIT_16(BT_UUID_GATT_CCC_VAL);
static const uint8_t midi_service_bytes[] = {MIDI_SERVICE_UUID};

static const uint8_t name_request_first[] = {
    0x80, 0x80, 0xf0, 0x00, 0x0e, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x02, 0x01, 0x02, 0x04, 0x00, 0xf7,
};
static const uint8_t name_request_second[] = {
    0x80, 0x80, 0xf0, 0x03, 0x05, 0x00, 0x01, 0x00,
    0x00, 0x00, 0x02, 0x01, 0x02, 0x02, 0x04, 0xf7,
};

enum app_event_type {
    APP_EVENT_CANDIDATE,
    APP_EVENT_CONNECTED,
    APP_EVENT_DISCONNECTED,
    APP_EVENT_MTU,
    APP_EVENT_DISCOVERY,
    APP_EVENT_SUBSCRIBED,
    APP_EVENT_SUBSCRIPTION_LOST,
    APP_EVENT_NOTIFICATION,
    APP_EVENT_DIAGNOSTIC,
    APP_EVENT_SECURITY,
};

enum discovery_stage {
    DISCOVERY_MIDI_SERVICE,
    DISCOVERY_MIDI_CHARACTERISTIC,
    DISCOVERY_MIDI_CCC,
    DISCOVERY_DIAGNOSTIC_SERVICE,
    DISCOVERY_DIAGNOSTIC_CHARACTERISTIC,
};

struct app_event {
    enum app_event_type type;
    uint32_t generation;
    int status;
    uint16_t length;
    union {
        bt_addr_le_t address;
        struct {
            enum discovery_stage stage;
            uint16_t handle;
            uint16_t end_handle;
            uint16_t value_handle;
            uint8_t properties;
        } discovery;
        uint8_t data[GP5_DIAGNOSTIC_MAX_SIZE];
    } value;
};

K_MSGQ_DEFINE(app_events, sizeof(struct app_event), APP_EVENT_COUNT, 4);

static struct bt_conn *proxy_connection;
static struct bt_gatt_discover_params discover_params;
static struct bt_gatt_exchange_params mtu_params;
static struct bt_gatt_subscribe_params subscription_params;
static struct bt_gatt_read_params read_params;
static enum discovery_stage active_discovery;
static uint16_t midi_value_handle;
static uint16_t midi_service_end;
static uint16_t diagnostic_value_handle;
static uint16_t diagnostic_service_end;
static bool subscribed;
static bool scanning;
static bool address_filter_enabled;
static bt_addr_le_t selected_address;
static atomic_t connection_generation;
static atomic_t connecting;
static atomic_t proxy_connected;
static atomic_t scan_candidate_queued;
static atomic_t diagnostic_reading;
static uint32_t app_generation;
static struct k_spinlock scan_candidates_lock;
static struct gp5_scan_tracker scan_tracker;
static bt_addr_le_t scan_candidates[MAX_SCAN_CANDIDATES];
static size_t scan_candidate_count;
static bool scan_candidates_overflow;
static bool candidate_decision_pending;
static bool ambiguous_proxy;
static uint32_t candidate_decision_deadline;

static uint8_t diagnostic_rx[GP5_DIAGNOSTIC_MAX_SIZE];
static size_t diagnostic_rx_length;

static struct gp5_current_state current_state;
static bool diagnostic_error;
static bool query_waiting;
static bool query_error;
static bool preset_refresh_pending;
static bool session_display_ready;
static bool controller_refreshing;
static uint8_t query_attempts;
static uint32_t query_deadline;
static uint32_t preset_refresh_deadline;
static uint32_t controller_refresh_started_ms;
static bool name_requests_pending;
static bool name_transfer_active;
static bool name_retry_pending;
static bool names_complete;
static bool names_error;
static uint8_t name_attempts;
static uint32_t second_name_request_deadline;
static uint32_t name_transfer_deadline;
static uint32_t name_retry_deadline;
static uint32_t next_diagnostic_poll;
static uint16_t proxy_mtu;
static uint16_t pedal_mtu;
static bool diagnostic_pair_pending;
static bool diagnostic_discovery_missing;
static uint32_t diagnostic_discovery_retry;
static struct gp5_diagnostic first_diagnostic;
static struct gp5_name_collector name_collector;
static char last_rendered_status[24];
static uint32_t next_screen_attempt;
static int last_screen_error;

static void process_event(const struct app_event *event);
static void service_deadlines(void);
static void update_screen(void);
static void begin_query(void);
static void begin_name_transfer(void);
static void start_diagnostic_read(void);

static uint32_t now_ms(void)
{
    return k_uptime_get_32();
}

static bool deadline_reached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

static void queue_event(const struct app_event *event)
{
    int err = k_msgq_put(&app_events, event, K_NO_WAIT);
    if (err != 0) {
        LOG_ERR("Application event queue full; event %u dropped", event->type);
    }
}

static struct app_event new_event(enum app_event_type type)
{
    struct app_event event = {
        .type = type,
        .generation = (uint32_t)atomic_get(&connection_generation),
    };
    return event;
}

struct scan_advertisement {
    bool has_proxy_name;
    bool has_other_complete_name;
    bool has_midi_service;
};

static bool parse_scan_advertisement(struct bt_data *data, void *context)
{
    struct scan_advertisement *result = context;
    if (data->type == BT_DATA_NAME_COMPLETE) {
        if (gp5_scan_is_proxy_name(data->data, data->data_len)) {
            result->has_proxy_name = true;
        } else {
            result->has_other_complete_name = true;
        }
    }
    if (data->type != BT_DATA_UUID128_ALL &&
        data->type != BT_DATA_UUID128_SOME) {
        return true;
    }

    for (size_t offset = 0; offset + sizeof(midi_service_bytes) <= data->data_len;
         offset += sizeof(midi_service_bytes)) {
        if (memcmp(data->data + offset, midi_service_bytes,
                   sizeof(midi_service_bytes)) == 0) {
            result->has_midi_service = true;
            break;
        }
    }
    return true;
}

static void scan_received(const struct bt_le_scan_recv_info *info,
                          struct net_buf_simple *advertisement)
{
    if (atomic_get(&connecting) != 0 ||
        atomic_get(&proxy_connected) != 0 ||
        (address_filter_enabled &&
         bt_addr_le_cmp(info->addr, &selected_address) != 0)) {
        return;
    }
    struct scan_advertisement parsed = {0};
    bt_data_parse(advertisement, parse_scan_advertisement, &parsed);
    uint8_t address[GP5_SCAN_ADDRESS_SIZE] = {info->addr->type};
    memcpy(&address[1], info->addr->a.val, sizeof(info->addr->a.val));
    k_spinlock_key_t key = k_spin_lock(&scan_candidates_lock);
    bool match = gp5_scan_match(
        &scan_tracker, address, now_ms(),
        (info->adv_props & BT_GAP_ADV_PROP_SCAN_RESPONSE) != 0U,
        (info->adv_props & BT_GAP_ADV_PROP_CONNECTABLE) != 0U,
        parsed.has_proxy_name, parsed.has_other_complete_name,
        parsed.has_midi_service);
    k_spin_unlock(&scan_candidates_lock, key);
    if (!match) {
        return;
    }

    if (address_filter_enabled) {
        struct app_event event = new_event(APP_EVENT_CANDIDATE);
        bt_addr_le_copy(&event.value.address, info->addr);
        if (!atomic_cas(&scan_candidate_queued, 0, 1)) {
            return;
        }
        if (k_msgq_put(&app_events, &event, K_NO_WAIT) != 0) {
            atomic_clear(&scan_candidate_queued);
            LOG_ERR("Cannot queue selected proxy scan result");
        }
        return;
    }

    key = k_spin_lock(&scan_candidates_lock);
    bool known = false;
    for (size_t i = 0; i < scan_candidate_count; ++i) {
        if (bt_addr_le_cmp(&scan_candidates[i], info->addr) == 0) {
            known = true;
            break;
        }
    }
    if (!known) {
        if (scan_candidate_count < MAX_SCAN_CANDIDATES) {
            bt_addr_le_copy(&scan_candidates[scan_candidate_count++], info->addr);
        } else {
            scan_candidates_overflow = true;
        }
    }
    k_spin_unlock(&scan_candidates_lock, key);

    if (!atomic_cas(&scan_candidate_queued, 0, 1)) {
        return;
    }
    struct app_event event = new_event(APP_EVENT_CANDIDATE);
    if (k_msgq_put(&app_events, &event, K_NO_WAIT) != 0) {
        atomic_clear(&scan_candidate_queued);
        LOG_ERR("Cannot queue proxy scan result");
    }
}

static struct bt_le_scan_cb scan_callbacks = {
    .recv = scan_received,
};

static void connected(struct bt_conn *conn, uint8_t error)
{
    ARG_UNUSED(conn);
    struct app_event event = new_event(APP_EVENT_CONNECTED);
    event.status = error;
    queue_event(&event);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    ARG_UNUSED(conn);
    atomic_inc(&connection_generation);
    struct app_event event = new_event(APP_EVENT_DISCONNECTED);
    event.status = reason;
    queue_event(&event);
}

static void security_changed(struct bt_conn *conn, bt_security_t level,
                             enum bt_security_err error)
{
    ARG_UNUSED(conn);
    struct app_event event = new_event(APP_EVENT_SECURITY);
    event.status = (int)error;
    event.length = (uint16_t)level;
    queue_event(&event);
}

BT_CONN_CB_DEFINE(connection_callbacks) = {
    .connected = connected,
    .disconnected = disconnected,
    .security_changed = security_changed,
};

static void mtu_exchanged(struct bt_conn *conn, uint8_t error,
                          struct bt_gatt_exchange_params *params)
{
    ARG_UNUSED(params);
    struct app_event event = new_event(APP_EVENT_MTU);
    event.status = error;
    event.length = bt_gatt_get_mtu(conn);
    queue_event(&event);
}

static uint8_t discovery_result(struct bt_conn *conn,
                                const struct bt_gatt_attr *attribute,
                                struct bt_gatt_discover_params *params)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    struct app_event event = new_event(APP_EVENT_DISCOVERY);
    event.value.discovery.stage = active_discovery;

    if (attribute == NULL) {
        event.status = -ENOENT;
    } else if (active_discovery == DISCOVERY_MIDI_SERVICE ||
               active_discovery == DISCOVERY_DIAGNOSTIC_SERVICE) {
        const struct bt_gatt_service_val *service = attribute->user_data;
        event.value.discovery.handle = attribute->handle;
        event.value.discovery.end_handle = service->end_handle;
    } else if (active_discovery == DISCOVERY_MIDI_CHARACTERISTIC ||
               active_discovery == DISCOVERY_DIAGNOSTIC_CHARACTERISTIC) {
        const struct bt_gatt_chrc *characteristic = attribute->user_data;
        event.value.discovery.handle = attribute->handle;
        event.value.discovery.value_handle = characteristic->value_handle;
        event.value.discovery.properties = characteristic->properties;
    } else {
        event.value.discovery.handle = attribute->handle;
    }

    queue_event(&event);
    return BT_GATT_ITER_STOP;
}

static int start_discovery(enum discovery_stage stage, uint16_t start_handle,
                           uint16_t end_handle, const struct bt_uuid *uuid,
                           uint8_t type)
{
    if (proxy_connection == NULL || start_handle > end_handle) {
        return -EINVAL;
    }

    active_discovery = stage;
    memset(&discover_params, 0, sizeof(discover_params));
    discover_params.func = discovery_result;
    discover_params.start_handle = start_handle;
    discover_params.end_handle = end_handle;
    discover_params.uuid = uuid;
    discover_params.type = type;
    return bt_gatt_discover(proxy_connection, &discover_params);
}

static void subscription_complete(struct bt_conn *conn, uint8_t error,
                                  struct bt_gatt_subscribe_params *params)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    struct app_event event = new_event(APP_EVENT_SUBSCRIBED);
    event.status = error;
    queue_event(&event);
}

static uint8_t midi_notification(struct bt_conn *conn,
                                 struct bt_gatt_subscribe_params *params,
                                 const void *data, uint16_t length)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);

    struct app_event event = new_event(
        data == NULL ? APP_EVENT_SUBSCRIPTION_LOST : APP_EVENT_NOTIFICATION);
    if (data != NULL) {
        if (length > sizeof(event.value.data)) {
            LOG_ERR("MIDI notification too large: %u bytes", length);
            return BT_GATT_ITER_CONTINUE;
        }
        event.length = length;
        memcpy(event.value.data, data, length);
    }
    queue_event(&event);
    return BT_GATT_ITER_CONTINUE;
}

static uint8_t diagnostic_read_complete(struct bt_conn *conn, uint8_t error,
                                        struct bt_gatt_read_params *params,
                                        const void *data, uint16_t length)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);

    if (error != 0U) {
        struct app_event event = new_event(APP_EVENT_DIAGNOSTIC);
        event.status = -(int)error;
        queue_event(&event);
        atomic_clear(&diagnostic_reading);
        return BT_GATT_ITER_STOP;
    }

    if (data != NULL && length > 0U) {
        if ((size_t)length > sizeof(diagnostic_rx) - diagnostic_rx_length) {
            struct app_event event = new_event(APP_EVENT_DIAGNOSTIC);
            event.status = -EMSGSIZE;
            queue_event(&event);
            atomic_clear(&diagnostic_reading);
            return BT_GATT_ITER_STOP;
        }
        memcpy(diagnostic_rx + diagnostic_rx_length, data, length);
        diagnostic_rx_length += length;
        return BT_GATT_ITER_CONTINUE;
    }

    struct app_event event = new_event(APP_EVENT_DIAGNOSTIC);
    event.length = (uint16_t)diagnostic_rx_length;
    if (diagnostic_rx_length <= sizeof(event.value.data)) {
        memcpy(event.value.data, diagnostic_rx, diagnostic_rx_length);
    } else {
        event.status = -EMSGSIZE;
    }
    queue_event(&event);
    atomic_clear(&diagnostic_reading);
    return BT_GATT_ITER_STOP;
}

static int send_midi(const uint8_t *data, size_t length)
{
    if (proxy_connection == NULL || !subscribed || midi_value_handle == 0U ||
        data == NULL || length == 0U) {
        return -EINVAL;
    }
    uint16_t mtu = bt_gatt_get_mtu(proxy_connection);
    if (mtu <= 3U || length > (size_t)(mtu - 3U)) {
        return -EMSGSIZE;
    }
    return bt_gatt_write_without_response(proxy_connection, midi_value_handle,
                                          data, (uint16_t)length, false);
}

static int begin_scan(void)
{
    if (scanning) {
        return 0;
    }

    atomic_clear(&scan_candidate_queued);
    k_spinlock_key_t key = k_spin_lock(&scan_candidates_lock);
    memset(&scan_tracker, 0, sizeof(scan_tracker));
    scan_candidate_count = 0U;
    scan_candidates_overflow = false;
    k_spin_unlock(&scan_candidates_lock, key);

    static const struct bt_le_scan_param scan_parameters =
        BT_LE_SCAN_PARAM_INIT(BT_LE_SCAN_TYPE_ACTIVE, 0, 155, 107);
    int err = bt_le_scan_start(&scan_parameters, NULL);
    if (err == 0 || err == -EALREADY) {
        scanning = true;
        return 0;
    }
    LOG_ERR("Proxy scan start failed: %d", err);
    return err;
}

static void disconnect_proxy(const char *reason)
{
    LOG_ERR("Disconnecting proxy link: %s", reason);
    if (proxy_connection != NULL) {
        int err = bt_conn_disconnect(proxy_connection,
                                     BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        if (err != 0 && err != -ENOTCONN) {
            LOG_ERR("Proxy disconnect request failed: %d", err);
        }
    }
}

static void clear_pedal_session(void)
{
    query_waiting = false;
    query_error = false;
    preset_refresh_pending = false;
    session_display_ready = false;
    controller_refreshing = false;
    name_requests_pending = false;
    name_transfer_active = false;
    name_retry_pending = false;
    names_complete = false;
    names_error = false;
    name_attempts = 0;
    memset(&name_collector, 0, sizeof(name_collector));
}

static void begin_name_request_pair(void)
{
    int err = send_midi(name_request_first, sizeof(name_request_first));
    if (err != 0) {
        LOG_ERR("First preset-name request failed: %d", err);
    }
    name_requests_pending = true;
    second_name_request_deadline = now_ms() + NAME_REQUEST_GAP_MS;
    name_transfer_active = true;
    name_transfer_deadline = second_name_request_deadline + NAME_TRANSFER_TIMEOUT_MS;
}

static void begin_name_transfer(void)
{
    if (!current_state.pedal_ready || name_transfer_active || names_complete ||
        name_retry_pending || names_error) {
        return;
    }
    if (pedal_mtu < MAX_ATT_MTU_FOR_NAMES ||
        proxy_mtu < MAX_ATT_MTU_FOR_NAMES) {
        names_error = true;
        LOG_ERR("Preset names require MTU >= %u on both links (pedal %u, proxy %u)",
                MAX_ATT_MTU_FOR_NAMES, pedal_mtu, proxy_mtu);
        return;
    }

    memset(&name_collector, 0, sizeof(name_collector));
    name_attempts = 1U;
    begin_name_request_pair();
}

static void begin_query(void)
{
    if (!current_state.pedal_ready) {
        return;
    }

    uint8_t packet[16];
    gp5_build_current_query(packet);
    int err = send_midi(packet, sizeof(packet));
    if (err != 0) {
        LOG_ERR("Current-preset query write failed: %d", err);
    }
    query_attempts = 1U;
    query_waiting = true;
    query_deadline = now_ms() + QUERY_TIMEOUT_MS;
}

static void start_pedal_session(void)
{
    clear_pedal_session();
    begin_query();
}

static void handle_preset_response(uint8_t index)
{
    if (!gp5_current_state_preset_response(&current_state, app_generation, index)) {
        LOG_DBG("Ignoring preset response outside the active ready session");
        return;
    }

    if (current_state.pedal_ready) {
        query_waiting = false;
        query_error = false;
        controller_refreshing = false;
        if (!name_transfer_active && !names_complete && !names_error) {
            begin_name_transfer();
        }
    }

    LOG_INF("Valid current-preset response: index %u", index);
}

static void handle_notification(const struct app_event *event)
{
    uint8_t index;
    if (gp5_parse_preset_response(event->value.data, event->length, &index)) {
        handle_preset_response(index);
        return;
    }

    if (current_state.pedal_ready &&
        gp5_is_preset_command_echo(event->value.data, event->length)) {
        if (session_display_ready && !controller_refreshing) {
            controller_refreshing = true;
            controller_refresh_started_ms = now_ms();
        }
        current_state.current_index_known = false;
        query_waiting = false;
        query_error = false;
        preset_refresh_pending = true;
        preset_refresh_deadline = now_ms() + PRESET_REFRESH_DELAY_MS;
        return;
    }

    struct gp5_name_block block;
    enum gp5_name_frame_type type =
        gp5_decode_name_frame(event->value.data, event->length, &block);
    if (type == GP5_NAME_FRAME_END) {
        LOG_INF("Preset-name transfer end marker received");
        return;
    }
    if (type == GP5_NAME_FRAME_BLOCK && name_transfer_active) {
        if (!gp5_name_collector_add(&name_collector, &block)) {
            LOG_ERR("Conflicting or invalid preset-name block at index %u",
                    block.first_index);
            names_error = true;
            name_transfer_active = false;
            return;
        }
        if (gp5_name_collector_complete(&name_collector)) {
            names_complete = true;
            name_transfer_active = false;
            name_requests_pending = false;
            LOG_INF("Received all 100 preset names");
        }
    }
}

static void readiness_failure(const char *reason)
{
    LOG_ERR("Pedal diagnostics unavailable or invalid: %s", reason);
    diagnostic_error = true;
    gp5_current_state_diagnostics(&current_state, app_generation, false,
                                  false, false, NULL);
    diagnostic_pair_pending = false;
    clear_pedal_session();
    next_diagnostic_poll = now_ms() + DIAGNOSTIC_POLL_MS;
}

static void apply_diagnostic(const struct gp5_diagnostic *diagnostic)
{
    bool became_ready = false;
    bool was_ready = current_state.pedal_ready;
    if (!gp5_current_state_diagnostics(&current_state, app_generation, true,
                                       diagnostic->linked, diagnostic->ready,
                                       &became_ready)) {
        LOG_WRN("Ignoring diagnostics from a stale proxy session");
        return;
    }

    diagnostic_error = false;
    pedal_mtu = diagnostic->mtu;

    if (!diagnostic->linked || !diagnostic->ready) {
        if (was_ready) {
            LOG_WRN("GP-5 reports not ready; dropping current state and names");
        }
        clear_pedal_session();
    } else if (became_ready) {
        LOG_INF("GP-5 ready; starting current-preset synchronization");
        start_pedal_session();
    }

    next_diagnostic_poll = now_ms() + DIAGNOSTIC_POLL_MS;
}

static void start_diagnostic_read(void)
{
    if (proxy_connection == NULL || diagnostic_value_handle == 0U ||
        atomic_get(&diagnostic_reading) != 0) {
        return;
    }

    diagnostic_rx_length = 0U;
    atomic_set(&diagnostic_reading, 1);
    memset(&read_params, 0, sizeof(read_params));
    read_params.func = diagnostic_read_complete;
    read_params.handle_count = 1U;
    read_params.single.handle = diagnostic_value_handle;
    read_params.single.offset = 0U;
    int err = bt_gatt_read(proxy_connection, &read_params);
    if (err != 0) {
        atomic_clear(&diagnostic_reading);
        readiness_failure("read request failed");
    }
}

static void handle_diagnostic_event(const struct app_event *event)
{
    if (event->status != 0) {
        readiness_failure("GATT read failed");
        return;
    }

    struct gp5_diagnostic diagnostic;
    if (!gp5_parse_diagnostic(event->value.data, event->length, &diagnostic)) {
        readiness_failure("malformed or incomplete diagnostic report");
        return;
    }

    if (!diagnostic_pair_pending) {
        first_diagnostic = diagnostic;
        diagnostic_pair_pending = true;
        start_diagnostic_read();
        return;
    }

    diagnostic_pair_pending = false;
    if (first_diagnostic.linked != diagnostic.linked ||
        first_diagnostic.ready != diagnostic.ready ||
        first_diagnostic.mtu != diagnostic.mtu) {
        readiness_failure("diagnostic snapshots changed during long read");
        return;
    }

    apply_diagnostic(&diagnostic);
}

static void log_missing_names(void)
{
    uint8_t missing[(GP5_NAME_COUNT + 7U) / 8U];
    char indexes[400];
    size_t used = 0U;

    gp5_name_collector_missing(&name_collector, missing);
    indexes[0] = '\0';
    for (unsigned index = 0; index < GP5_NAME_COUNT; ++index) {
        if ((missing[index / 8U] & (1U << (index % 8U))) == 0U) {
            continue;
        }
        int written = snprintk(indexes + used, sizeof(indexes) - used,
                               "%s%u", used == 0U ? "" : ",", index);
        if (written < 0 || (size_t)written >= sizeof(indexes) - used) {
            break;
        }
        used += (size_t)written;
    }

    LOG_WRN("Missing preset name indexes: %s", indexes);
}

static void handle_discovery_event(const struct app_event *event)
{
    const enum discovery_stage stage = event->value.discovery.stage;
    int err;

    if (event->status != 0) {
        if (event->value.discovery.stage == DISCOVERY_DIAGNOSTIC_SERVICE ||
            event->value.discovery.stage == DISCOVERY_DIAGNOSTIC_CHARACTERISTIC) {
            diagnostic_discovery_missing = true;
            diagnostic_discovery_retry = now_ms() + 5000U;
            readiness_failure("diagnostics GATT attribute not found");
            return;
        }
        LOG_ERR("Required proxy GATT attribute not found (stage %u)", stage);
        disconnect_proxy("GATT discovery failed");
        return;
    }

    switch (stage) {
    case DISCOVERY_MIDI_SERVICE:
        midi_service_end = event->value.discovery.end_handle;
        err = start_discovery(DISCOVERY_MIDI_CHARACTERISTIC,
                              event->value.discovery.handle + 1U,
                              midi_service_end,
                              &midi_characteristic_uuid.uuid,
                              BT_GATT_DISCOVER_CHARACTERISTIC);
        break;
    case DISCOVERY_MIDI_CHARACTERISTIC:
        if ((event->value.discovery.properties &
             (BT_GATT_CHRC_NOTIFY | BT_GATT_CHRC_WRITE_WITHOUT_RESP)) !=
            (BT_GATT_CHRC_NOTIFY | BT_GATT_CHRC_WRITE_WITHOUT_RESP)) {
            disconnect_proxy("MIDI characteristic lacks notify/write-without-response");
            return;
        }
        midi_value_handle = event->value.discovery.value_handle;
        err = start_discovery(DISCOVERY_MIDI_CCC, midi_value_handle + 1U,
                              midi_service_end, &ccc_uuid.uuid,
                              BT_GATT_DISCOVER_DESCRIPTOR);
        break;
    case DISCOVERY_MIDI_CCC:
        memset(&subscription_params, 0, sizeof(subscription_params));
        subscription_params.value_handle = midi_value_handle;
        subscription_params.ccc_handle = event->value.discovery.handle;
        subscription_params.value = BT_GATT_CCC_NOTIFY;
        subscription_params.notify = midi_notification;
        subscription_params.subscribe = subscription_complete;
        atomic_set_bit(subscription_params.flags, BT_GATT_SUBSCRIBE_FLAG_VOLATILE);
        err = bt_gatt_subscribe(proxy_connection, &subscription_params);
        break;
    case DISCOVERY_DIAGNOSTIC_SERVICE:
        diagnostic_service_end = event->value.discovery.end_handle;
        err = start_discovery(DISCOVERY_DIAGNOSTIC_CHARACTERISTIC,
                              event->value.discovery.handle + 1U,
                              diagnostic_service_end,
                              &diagnostic_characteristic_uuid.uuid,
                              BT_GATT_DISCOVER_CHARACTERISTIC);
        break;
    case DISCOVERY_DIAGNOSTIC_CHARACTERISTIC:
        if ((event->value.discovery.properties & BT_GATT_CHRC_READ) == 0U) {
            disconnect_proxy("diagnostics characteristic is not readable");
            return;
        }
        diagnostic_value_handle = event->value.discovery.value_handle;
        diagnostic_pair_pending = false;
        start_diagnostic_read();
        return;
    default:
        disconnect_proxy("invalid discovery state");
        return;
    }

    if (err != 0) {
        LOG_ERR("GATT discovery/subscription request failed: %d", err);
        disconnect_proxy("GATT request failed");
    }
}

static void start_connection(const bt_addr_le_t *address)
{
    if (scanning) {
        int err = bt_le_scan_stop();
        if (err != 0 && err != -EALREADY) {
            LOG_ERR("Cannot stop scan before connecting: %d", err);
            atomic_clear(&scan_candidate_queued);
            return;
        }
        scanning = false;
    }

    const struct bt_conn_le_create_param create_parameters = {
        .options = BT_CONN_LE_OPT_NONE,
        .interval = 155U,
        .window = 107U,
        .timeout = 500U,
    };
    const struct bt_le_conn_param connection_parameters =
        BT_LE_CONN_PARAM_INIT(12U, 24U, 0U, 200U);

    int err = bt_conn_le_create(address, &create_parameters,
                                &connection_parameters, &proxy_connection);
    if (err != 0) {
        LOG_ERR("Proxy connection initiation failed: %d", err);
        proxy_connection = NULL;
        atomic_clear(&connecting);
        atomic_clear(&scan_candidate_queued);
        begin_scan();
        return;
    }

    atomic_set(&connecting, 1);
    ambiguous_proxy = false;
    if (!address_filter_enabled) {
        LOG_WRN("No proxy address selected; assuming exactly one GP5 Proxy is present");
    }
    LOG_INF("Connecting to GP5 Proxy service advertisement");
}

static void reset_proxy_state(void)
{
    atomic_clear(&proxy_connected);
    subscribed = false;
    midi_value_handle = 0U;
    midi_service_end = 0U;
    diagnostic_value_handle = 0U;
    diagnostic_service_end = 0U;
    atomic_clear(&diagnostic_reading);
    diagnostic_pair_pending = false;
    diagnostic_discovery_missing = false;
    diagnostic_discovery_retry = 0U;
    proxy_mtu = 0U;
    pedal_mtu = 0U;
    diagnostic_error = false;
    gp5_current_state_init(&current_state,
                           (uint32_t)atomic_get(&connection_generation));
    clear_pedal_session();
}

static void process_event(const struct app_event *event)
{
    if (event->type != APP_EVENT_CANDIDATE &&
        event->generation != (uint32_t)atomic_get(&connection_generation)) {
        return;
    }

    switch (event->type) {
    case APP_EVENT_CANDIDATE:
        if (atomic_get(&connecting) == 0 &&
            atomic_get(&proxy_connected) == 0) {
            if (address_filter_enabled) {
                start_connection(&event->value.address);
            } else {
                candidate_decision_pending = true;
                candidate_decision_deadline = now_ms() + PROXY_SCAN_SETTLE_MS;
            }
        }
        break;
    case APP_EVENT_CONNECTED:
        atomic_clear(&connecting);
        if (event->status != 0) {
            LOG_ERR("Proxy connection failed: %d", event->status);
            if (proxy_connection != NULL) {
                bt_conn_unref(proxy_connection);
                proxy_connection = NULL;
            }
            atomic_clear(&scan_candidate_queued);
            begin_scan();
            break;
        }

        atomic_set(&proxy_connected, 1);
        app_generation = event->generation;
        gp5_current_state_init(&current_state, app_generation);
        LOG_INF("Connected to proxy; requesting ATT MTU");
        mtu_params.func = mtu_exchanged;
        int err = bt_gatt_exchange_mtu(proxy_connection, &mtu_params);
        if (err != 0) {
            LOG_WRN("ATT MTU exchange request failed: %d; using current MTU", err);
            struct app_event mtu_event = new_event(APP_EVENT_MTU);
            mtu_event.length = bt_gatt_get_mtu(proxy_connection);
            queue_event(&mtu_event);
        }
        break;
    case APP_EVENT_DISCONNECTED:
        LOG_WRN("Proxy disconnected (reason 0x%02x)", event->status);
        reset_proxy_state();
        atomic_clear(&connecting);
        if (proxy_connection != NULL) {
            bt_conn_unref(proxy_connection);
            proxy_connection = NULL;
        }
        atomic_clear(&scan_candidate_queued);
        begin_scan();
        break;
    case APP_EVENT_MTU:
        proxy_mtu = event->length;
        LOG_INF("Display-to-proxy ATT MTU: %u", proxy_mtu);
        err = start_discovery(DISCOVERY_MIDI_SERVICE,
                              BT_ATT_FIRST_ATTRIBUTE_HANDLE,
                              BT_ATT_LAST_ATTRIBUTE_HANDLE,
                              &midi_service_uuid.uuid,
                              BT_GATT_DISCOVER_PRIMARY);
        if (err != 0) {
            LOG_ERR("MIDI service discovery request failed: %d", err);
            disconnect_proxy("MIDI service discovery start failed");
        }
        break;
    case APP_EVENT_DISCOVERY:
        handle_discovery_event(event);
        break;
    case APP_EVENT_SUBSCRIBED:
        if (event->status != 0) {
            LOG_ERR("MIDI subscription failed: %d", event->status);
            disconnect_proxy("MIDI subscription failed");
            break;
        }
        subscribed = true;
        LOG_INF("MIDI notifications subscribed");
        err = start_discovery(DISCOVERY_DIAGNOSTIC_SERVICE,
                              BT_ATT_FIRST_ATTRIBUTE_HANDLE,
                              BT_ATT_LAST_ATTRIBUTE_HANDLE,
                              &diagnostic_service_uuid.uuid,
                              BT_GATT_DISCOVER_PRIMARY);
        if (err != 0) {
            readiness_failure("diagnostics service discovery failed");
        }
        break;
    case APP_EVENT_SUBSCRIPTION_LOST:
        subscribed = false;
        readiness_failure("MIDI notification subscription lost");
        disconnect_proxy("MIDI subscription lost");
        break;
    case APP_EVENT_NOTIFICATION:
        if (subscribed && event->length <= APP_MIDI_MAX_SIZE) {
            handle_notification(event);
        }
        break;
    case APP_EVENT_DIAGNOSTIC:
        handle_diagnostic_event(event);
        break;
    case APP_EVENT_SECURITY:
        if (event->status != 0) {
            LOG_ERR("BLE security procedure failed: %d", event->status);
        } else {
            LOG_INF("BLE link security level %u; this is not authenticated identity",
                    event->length);
        }
        break;
    }
}

static void service_deadlines(void)
{
    uint32_t now = now_ms();
    int err;

    if (candidate_decision_pending &&
        deadline_reached(now, candidate_decision_deadline) &&
        atomic_get(&connecting) == 0 && atomic_get(&proxy_connected) == 0) {
        bt_addr_le_t candidate;
        bool have_single_candidate;
        k_spinlock_key_t key = k_spin_lock(&scan_candidates_lock);
        have_single_candidate = scan_candidate_count == 1U &&
                                !scan_candidates_overflow;
        if (have_single_candidate) {
            bt_addr_le_copy(&candidate, &scan_candidates[0]);
        }
        bool multiple_candidates = scan_candidates_overflow ||
                                   scan_candidate_count > 1U;
        scan_candidate_count = 0U;
        scan_candidates_overflow = false;
        atomic_clear(&scan_candidate_queued);
        k_spin_unlock(&scan_candidates_lock, key);
        candidate_decision_pending = false;

        if (have_single_candidate) {
            start_connection(&candidate);
        } else if (multiple_candidates) {
            ambiguous_proxy = true;
            LOG_ERR("Multiple GP5 Proxy advertisements found; set GP5_PROXY_ADDRESS");
        }
    }

    if (atomic_get(&proxy_connected) == 0) {
        return;
    }

    if (diagnostic_discovery_missing &&
        atomic_get(&diagnostic_reading) == 0 &&
        deadline_reached(now, diagnostic_discovery_retry)) {
        diagnostic_discovery_missing = false;
        err = start_discovery(DISCOVERY_DIAGNOSTIC_SERVICE,
                              BT_ATT_FIRST_ATTRIBUTE_HANDLE,
                              BT_ATT_LAST_ATTRIBUTE_HANDLE,
                              &diagnostic_service_uuid.uuid,
                              BT_GATT_DISCOVER_PRIMARY);
        if (err != 0) {
            diagnostic_discovery_missing = true;
            diagnostic_discovery_retry = now + 5000U;
            readiness_failure("diagnostics rediscovery request failed");
        }
        return;
    }

    if (diagnostic_value_handle != 0U &&
        atomic_get(&diagnostic_reading) == 0 &&
        deadline_reached(now, next_diagnostic_poll)) {
        start_diagnostic_read();
    }

    if (preset_refresh_pending &&
        deadline_reached(now, preset_refresh_deadline)) {
        preset_refresh_pending = false;
        begin_query();
    }

    if (query_waiting) {
        enum gp5_retry_decision decision =
            gp5_retry_decide(now, query_deadline, query_attempts,
                             QUERY_MAX_ATTEMPTS);
        if (decision == GP5_RETRY_NOW) {
            uint8_t packet[16];
            gp5_build_current_query(packet);
            int err = send_midi(packet, sizeof(packet));
            if (err != 0) {
                LOG_ERR("Current-preset query retry %u failed: %d",
                        query_attempts + 1U, err);
            }
            ++query_attempts;
            query_deadline = now + QUERY_TIMEOUT_MS * query_attempts;
        } else if (decision == GP5_RETRY_EXHAUSTED) {
            query_waiting = false;
            query_error = true;
            controller_refreshing = false;
            LOG_ERR("No valid current-preset response after %u attempts",
                    query_attempts);
            begin_name_transfer();
        }
    }

    if (name_requests_pending &&
        deadline_reached(now, second_name_request_deadline)) {
        int err = send_midi(name_request_second, sizeof(name_request_second));
        if (err != 0) {
            LOG_ERR("Second preset-name request failed: %d", err);
        }
        name_requests_pending = false;
        name_transfer_deadline = now + NAME_TRANSFER_TIMEOUT_MS;
    }

    if (name_transfer_active && !name_requests_pending) {
        enum gp5_retry_decision decision =
            gp5_retry_decide(now, name_transfer_deadline, name_attempts,
                             NAME_TRANSFER_MAX_ATTEMPTS);
        if (decision == GP5_RETRY_NOW) {
            name_transfer_active = false;
            ++name_attempts;
            name_retry_pending = true;
            name_retry_deadline = now + (uint32_t)name_attempts * 1000U;
            LOG_WRN("Name transfer incomplete (%u/100); retry %u scheduled",
                    name_collector.count, name_attempts);
        } else if (decision == GP5_RETRY_EXHAUSTED) {
            name_transfer_active = false;
            names_error = true;
            log_missing_names();
            LOG_ERR("Name transfer incomplete after %u attempts (%u/100 names)",
                    name_attempts, name_collector.count);
        }
    }

    if (name_retry_pending && deadline_reached(now, name_retry_deadline)) {
        name_retry_pending = false;
        memset(&name_collector, 0, sizeof(name_collector));
        begin_name_request_pair();
    }
}

static const char *status_text(void)
{
    if (atomic_get(&proxy_connected) == 0) {
        if (ambiguous_proxy) {
            return "MULTIPLE PROXIES";
        }
        return atomic_get(&connecting) != 0 ? "CONNECTING" : "SEARCHING";
    }
    if (!subscribed) {
        return "SUBSCRIBING";
    }
    if (diagnostic_error) {
        return "DIAGNOSTIC ERROR";
    }
    if (diagnostic_value_handle == 0U) {
        return "SUBSCRIBING";
    }
    if (!current_state.diagnostics_known) {
        return "CHECK PEDAL";
    }
    if (!current_state.pedal_ready) {
        return "PEDAL OFFLINE";
    }
    if (query_waiting && !session_display_ready) {
        return "INITIALIZED";
    }
    if (!current_state.current_index_known) {
        return query_error ? "QUERY ERROR" : "INITIALIZED";
    }
    if (proxy_mtu < MAX_ATT_MTU_FOR_NAMES ||
        pedal_mtu < MAX_ATT_MTU_FOR_NAMES) {
        return "MTU TOO SMALL";
    }
    if (names_error) {
        return query_error ? "QUERY/NAMES ERROR" : "NAMES ERROR";
    }
    if (!names_complete) {
        static char loading_status[24];
        snprintk(loading_status, sizeof(loading_status), "LOADING %u/100",
                 name_collector.count);
        return loading_status;
    }
    if (name_collector.names[current_state.current_index][0] == '\0') {
        return "NAME UNAVAILABLE";
    }
    return query_error ? "QUERY ERROR" : "READY";
}

static void update_screen(void)
{
    const char *status = status_text();
    const char *name = NULL;
    if (current_state.pedal_ready && current_state.current_index_known &&
        names_complete) {
        name = name_collector.names[current_state.current_index];
    }

    if (strcmp(status, "READY") == 0) {
        session_display_ready = true;
    }

    if (strcmp(status, last_rendered_status) != 0) {
        LOG_INF("Display state: %s", status);
        strncpy(last_rendered_status, status, sizeof(last_rendered_status) - 1U);
        last_rendered_status[sizeof(last_rendered_status) - 1U] = '\0';
    }

    if (!gp5_screen_available() ||
        !deadline_reached(now_ms(), next_screen_attempt)) {
        return;
    }

    bool operational = session_display_ready &&
                       atomic_get(&proxy_connected) != 0 && subscribed &&
                       current_state.diagnostics_known &&
                       current_state.pedal_ready && !diagnostic_error &&
                       !query_error && !names_error && names_complete &&
                       proxy_mtu >= MAX_ATT_MTU_FOR_NAMES &&
                       pedal_mtu >= MAX_ATT_MTU_FOR_NAMES;
    enum gp5_presentation_mode mode = gp5_presentation_select(
        operational, name != NULL && name[0] != '\0', controller_refreshing,
        now_ms(), controller_refresh_started_ms);
    const char *screen_status = status;
    const char *screen_name = name;
    if (mode == GP5_PRESENT_NAME) {
        screen_status = NULL;
    } else if (mode == GP5_PRESENT_DOTS || mode == GP5_PRESENT_BLANK) {
        screen_status = NULL;
        screen_name = mode == GP5_PRESENT_DOTS ? "..." : NULL;
    }
    int err = gp5_screen_render(screen_status, screen_name);
    if (err != 0 && err != last_screen_error) {
        LOG_ERR("OLED render failed: %d", err);
    }
    last_screen_error = err;
    if (err != 0) {
        next_screen_attempt = now_ms() + 1000U;
    }
}

int main(void)
{
    int err = gp5_screen_init();
    if (err != 0) {
        LOG_WRN("OLED is not configured or unavailable (%d); BLE synchronization will continue",
                err);
    }

    err = bt_enable(NULL);
    if (err != 0) {
        LOG_ERR("Bluetooth initialization failed: %d", err);
        return err;
    }

    if (GP5_PROXY_ADDRESS[0] != '\0') {
        err = bt_addr_le_from_str(GP5_PROXY_ADDRESS, GP5_PROXY_ADDRESS_TYPE,
                                  &selected_address);
        if (err != 0) {
            LOG_ERR("Invalid GP5_PROXY_ADDRESS (%d)", err);
            return err;
        }
        address_filter_enabled = true;
        LOG_INF("Scanning only for configured proxy address");
    }

    err = bt_le_scan_cb_register(&scan_callbacks);
    if (err != 0) {
        LOG_ERR("Scan callback registration failed: %d", err);
        return err;
    }

    err = begin_scan();
    if (err != 0) {
        LOG_ERR("Initial proxy scan failed: %d", err);
        return err;
    }

    for (;;) {
        struct app_event event;
        if (k_msgq_get(&app_events, &event, K_MSEC(20)) == 0) {
            process_event(&event);
        }
        service_deadlines();
        update_screen();
    }
}
