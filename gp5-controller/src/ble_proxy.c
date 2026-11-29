#include "ble_proxy.h"
#include "hardware.h"
#include "scan_match.h"
#include "storage.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#ifndef GP5_REMOTE_UF2_ENABLED
#define GP5_REMOTE_UF2_ENABLED 0
#endif

#if GP5_REMOTE_UF2_ENABLED
#include <hal/nrf_power.h>
#include <zephyr/sys/reboot.h>
#endif

LOG_MODULE_REGISTER(gp5_ble, LOG_LEVEL_INF);

#define MIDI_SERVICE_UUID BT_UUID_128_ENCODE(0x03b80e5a, 0xede8, 0x4b33, 0xa751, 0x6ce34ec4c700)
#define MIDI_CHAR_UUID BT_UUID_128_ENCODE(0x7772e5db, 0x3868, 0x4112, 0xa1a9, 0xf2669d106bf3)
#define CONFIG_SERVICE_UUID BT_UUID_128_ENCODE(0x9c7b1000, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)
#define CONFIG_CHAR_UUID BT_UUID_128_ENCODE(0x9c7b1001, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)
#define DIAGNOSTIC_CHAR_UUID BT_UUID_128_ENCODE(0x9c7b1002, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)
#if GP5_REMOTE_UF2_ENABLED
#define UF2_CHAR_UUID BT_UUID_128_ENCODE(0x9c7b1003, 0x6e4d, 0x4f42, 0x9a31, 0x2d5e8b0c7f60)
static const struct bt_uuid_128 uf2_char_uuid = BT_UUID_INIT_128(UF2_CHAR_UUID);
#endif

static const struct bt_uuid_128 midi_service_uuid = BT_UUID_INIT_128(MIDI_SERVICE_UUID);
static const struct bt_uuid_128 midi_char_uuid = BT_UUID_INIT_128(MIDI_CHAR_UUID);
static const struct bt_uuid_128 config_service_uuid = BT_UUID_INIT_128(CONFIG_SERVICE_UUID);
static const struct bt_uuid_128 config_char_uuid = BT_UUID_INIT_128(CONFIG_CHAR_UUID);
static const struct bt_uuid_128 diagnostic_char_uuid = BT_UUID_INIT_128(DIAGNOSTIC_CHAR_UUID);
static const struct bt_uuid_16 ccc_uuid = BT_UUID_INIT_16(BT_UUID_GATT_CCC_VAL);
static const uint8_t midi_service_bytes[] = { MIDI_SERVICE_UUID };
static const char proxy_name[] = "GP5 Proxy";

K_MUTEX_DEFINE(link_lock);
static struct bt_conn *central;
static struct bt_conn *peripheral;
static uint16_t midi_value_handle;
static atomic_t midi_ready;
static atomic_t midi_ready_generation;
static atomic_t boot_to_ready_ms;
static uint32_t boot_started_at_ms;
static atomic_t shutting_down;
enum connect_phase { CONNECT_IDLE, CONNECT_CLEAR_KEYS, CONNECT_CREATE };
static atomic_t connecting;
static atomic_t scanning;
static atomic_t midi_generation;
static atomic_t config_generation;
enum midi_phase { MIDI_OFFLINE, MIDI_PAIRING, MIDI_MTU, MIDI_SERVICE,
                  MIDI_CHARACTERISTIC, MIDI_NEXT_CHARACTERISTIC, MIDI_CCC,
                  MIDI_SUBSCRIBING, MIDI_READY };
static atomic_t midi_phase;
static atomic_t last_midi_error;
static atomic_t last_failure_phase;
static atomic_t last_failure_start;
static atomic_t last_failure_end;
static atomic_t last_disconnect_reason;
static atomic_t sent_packets;
static atomic_t received_packets;
static bt_addr_le_t pending_address;
static uint8_t midi_value[512];
static uint16_t midi_value_length;
K_MUTEX_DEFINE(midi_value_lock);

struct api_request {
    struct bt_conn *conn;
    uint32_t generation;
    uint16_t length;
    uint8_t data[512];
};
K_MSGQ_DEFINE(api_requests, sizeof(struct api_request), 8, 4);

struct notification {
    struct bt_conn *conn;
    uint32_t generation;
    uint32_t queued_at;
    uint16_t length;
    bool api;
    uint8_t data[512];
};
K_MSGQ_DEFINE(notifications, sizeof(struct notification), 32, 4);

static void links_work_handler(struct k_work *work);
static void connect_work_handler(struct k_work *work);
static void notify_work_handler(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(links_work, links_work_handler);
K_WORK_DELAYABLE_DEFINE(connect_work, connect_work_handler);
K_WORK_DELAYABLE_DEFINE(notify_work, notify_work_handler);

#if GP5_REMOTE_UF2_ENABLED
static void uf2_reboot_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    nrf_power_gpregret_set(NRF_POWER, 0, 0x57);
    sys_reboot(SYS_REBOOT_COLD);
}
K_WORK_DELAYABLE_DEFINE(uf2_reboot_work, uf2_reboot_handler);
static atomic_t uf2_reboot_pending;

static ssize_t uf2_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                         const void *buffer, uint16_t length, uint16_t offset,
                         uint8_t flags)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(attr);
    if (flags != 0 || offset != 0 || length != 3 || memcmp(buffer, "UF2", 3) != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    }
    if (!atomic_cas(&uf2_reboot_pending, 0, 1)) {
        return BT_GATT_ERR(BT_ATT_ERR_PROCEDURE_IN_PROGRESS);
    }
    int err = k_work_schedule(&uf2_reboot_work, K_MSEC(1000));
    if (err < 0) {
        atomic_clear(&uf2_reboot_pending);
        LOG_ERR("Cannot schedule UF2 reboot: %d", err);
        return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }
    LOG_WRN("Unauthenticated UF2 reboot scheduled");
    return length;
}
#endif

static ssize_t midi_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                         void *buffer, uint16_t length, uint16_t offset);
static ssize_t midi_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                          const void *buffer, uint16_t length, uint16_t offset,
                          uint8_t flags);
static ssize_t config_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                            const void *buffer, uint16_t length, uint16_t offset,
                            uint8_t flags);
static ssize_t diagnostic_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                               void *buffer, uint16_t length, uint16_t offset);

static void midi_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    ARG_UNUSED(attr);
    ARG_UNUSED(value);
    atomic_inc(&midi_generation);
}

static void config_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    ARG_UNUSED(attr);
    ARG_UNUSED(value);
    atomic_inc(&config_generation);
}

BT_GATT_SERVICE_DEFINE(config_service,
    BT_GATT_PRIMARY_SERVICE(&config_service_uuid),
    BT_GATT_CHARACTERISTIC(&config_char_uuid.uuid,
        BT_GATT_CHRC_WRITE | BT_GATT_CHRC_NOTIFY,
        BT_GATT_PERM_WRITE, NULL, config_write, NULL),
    BT_GATT_CCC(config_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
    BT_GATT_CHARACTERISTIC(&diagnostic_char_uuid.uuid, BT_GATT_CHRC_READ,
        BT_GATT_PERM_READ, diagnostic_read, NULL, NULL)
#if GP5_REMOTE_UF2_ENABLED
    , BT_GATT_CHARACTERISTIC(&uf2_char_uuid.uuid, BT_GATT_CHRC_WRITE,
        BT_GATT_PERM_WRITE, NULL, uf2_write, NULL)
#endif
);

BT_GATT_SERVICE_DEFINE(midi_service,
    BT_GATT_PRIMARY_SERVICE(&midi_service_uuid),
    BT_GATT_CHARACTERISTIC(&midi_char_uuid.uuid,
        BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP |
        BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE,
        midi_read, midi_write, NULL),
    BT_GATT_CCC(midi_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

static const struct bt_gatt_attr *notification_attr(bool api)
{
    return api ? &config_service.attrs[2] : &midi_service.attrs[2];
}

static bool notification_enqueue(struct bt_conn *conn, uint32_t generation,
                                 bool api, const void *data, size_t length)
{
    if (atomic_get(&shutting_down)) {
        LOG_WRN("Notification rejected during shutdown");
        return false;
    }
    if (length > sizeof(((struct notification *)0)->data) ||
        (data == NULL && length != 0)) {
        LOG_ERR("Invalid notification of length %u", (unsigned)length);
        return false;
    }
    if (bt_gatt_get_mtu(conn) < 3 || length > bt_gatt_get_mtu(conn) - 3) {
        LOG_ERR("Notification %u exceeds MTU %u", (unsigned)length, bt_gatt_get_mtu(conn));
        return false;
    }
    struct notification item = {
        .conn = bt_conn_ref(conn),
        .generation = generation,
        .queued_at = k_uptime_get_32(),
        .length = (uint16_t)length,
        .api = api,
    };
    if (length != 0) {
        memcpy(item.data, data, length);
    }
    if (k_msgq_put(&notifications, &item, K_NO_WAIT) != 0) {
        bt_conn_unref(item.conn);
        LOG_ERR("BLE notification queue full");
        return false;
    }
    k_work_reschedule(&notify_work, K_NO_WAIT);
    return true;
}

static void notify_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (atomic_get(&shutting_down)) {
        return;
    }
    for (unsigned count = 0; count < 5; ++count) {
        struct notification item;
        if (k_msgq_peek(&notifications, &item) != 0) {
            return;
        }
        bool current;
        k_mutex_lock(&link_lock, K_FOREVER);
        current = peripheral == item.conn &&
                  item.generation == (uint32_t)atomic_get(
                      item.api ? &config_generation : &midi_generation);
        k_mutex_unlock(&link_lock);
        const struct bt_gatt_attr *attr = notification_attr(item.api);
        current = current && bt_gatt_is_subscribed(item.conn, attr, BT_GATT_CCC_NOTIFY);
        uint32_t lifetime = item.api ? 2000 : 10000;
        int err = 0;
        if (!current) {
            LOG_WRN("Discarding notification from ended subscription");
        } else if (k_uptime_get_32() - item.queued_at >= lifetime) {
            LOG_ERR("Notification expired after %u ms", lifetime);
        } else if (bt_gatt_get_mtu(item.conn) < 3 ||
                   item.length > bt_gatt_get_mtu(item.conn) - 3) {
            LOG_ERR("Queued notification exceeds negotiated MTU");
        } else {
            err = bt_gatt_notify(item.conn, attr, item.data, item.length);
            if (err == -ENOMEM || err == -EAGAIN || err == -EBUSY) {
                LOG_WRN("Notification deferred: %d", err);
                k_work_reschedule(&notify_work, K_MSEC(20));
                return;
            }
            if (err != 0) {
                LOG_ERR("Notification failed: %d", err);
            }
        }
        if (k_msgq_get(&notifications, &item, K_NO_WAIT) == 0) {
            bt_conn_unref(item.conn);
        }
    }
    if (k_msgq_num_used_get(&notifications) != 0) {
        k_work_reschedule(&notify_work, K_MSEC(20));
    }
}

static ssize_t midi_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                         void *buffer, uint16_t length, uint16_t offset)
{
    k_mutex_lock(&midi_value_lock, K_FOREVER);
    ssize_t result = bt_gatt_attr_read(conn, attr, buffer, length, offset,
                                       midi_value, midi_value_length);
    k_mutex_unlock(&midi_value_lock);
    return result;
}

static ssize_t midi_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                          const void *buffer, uint16_t length, uint16_t offset,
                          uint8_t flags)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(attr);
    ARG_UNUSED(flags);
    if (offset != 0 || length > sizeof(midi_value)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    k_mutex_lock(&midi_value_lock, K_FOREVER);
    memcpy(midi_value, buffer, length);
    midi_value_length = length;
    k_mutex_unlock(&midi_value_lock);
    if (!gp5_ble_send(buffer, length)) {
        LOG_ERR("MIDI write was not forwarded");
    }
    return length;
}

static ssize_t config_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                            const void *buffer, uint16_t length, uint16_t offset,
                            uint8_t flags)
{
    ARG_UNUSED(attr);
    ARG_UNUSED(flags);
    if (offset != 0 || length > sizeof(((struct api_request *)0)->data)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }
    if (bt_gatt_get_mtu(conn) < 135 ||
        !bt_gatt_is_subscribed(conn, notification_attr(true), BT_GATT_CCC_NOTIFY)) {
        LOG_ERR("Configuration requires subscription and MTU >= 135");
        return length;
    }
    struct api_request request = {
        .conn = bt_conn_ref(conn),
        .generation = (uint32_t)atomic_get(&config_generation),
        .length = length,
    };
    memcpy(request.data, buffer, length);
    if (k_msgq_put(&api_requests, &request, K_NO_WAIT) != 0) {
        bt_conn_unref(request.conn);
        LOG_ERR("Configuration request queue full");
        return BT_GATT_ERR(BT_ATT_ERR_INSUFFICIENT_RESOURCES);
    }
    return length;
}

void gp5_ble_process_api(struct gp5_presets *presets)
{
    struct api_request request;
    if (k_msgq_get(&api_requests, &request, K_NO_WAIT) != 0) {
        return;
    }
    k_mutex_lock(&link_lock, K_FOREVER);
    bool current = peripheral == request.conn &&
                   request.generation == (uint32_t)atomic_get(&config_generation);
    k_mutex_unlock(&link_lock);
    if (!current || !bt_gatt_is_subscribed(request.conn, notification_attr(true),
                                            BT_GATT_CCC_NOTIFY)) {
        LOG_WRN("Discarding configuration request from ended subscription");
        bt_conn_unref(request.conn);
        return;
    }
    uint8_t response[4 + GP5_MAP_SIZE];
    size_t length = gp5_handle_api(presets, request.data, request.length, response,
                                   gp5_storage_save, NULL);
    if (!notification_enqueue(request.conn, request.generation, true, response, length)) {
        LOG_ERR("Cannot queue configuration response");
    }
    bt_conn_unref(request.conn);
}

bool gp5_ble_send(const uint8_t *data, size_t length)
{
    struct bt_conn *conn = NULL;
    uint16_t handle = 0;
    k_mutex_lock(&link_lock, K_FOREVER);
    if (central != NULL && atomic_get(&midi_ready)) {
        conn = bt_conn_ref(central);
        handle = midi_value_handle;
    }
    k_mutex_unlock(&link_lock);
    if (conn == NULL) {
        LOG_ERR("GP-5 MIDI connection unavailable");
        return false;
    }
    uint16_t mtu = bt_gatt_get_mtu(conn);
    if (length > UINT16_MAX || mtu < 3 || length > mtu - 3 ||
        (data == NULL && length != 0)) {
        LOG_ERR("MIDI packet %u exceeds MTU %u or has invalid data", (unsigned)length, mtu);
        bt_conn_unref(conn);
        return false;
    }
    int err = bt_gatt_write_without_response(conn, handle, data, (uint16_t)length, false);
    bt_conn_unref(conn);
    if (err != 0) {
        atomic_set(&last_midi_error, err);
        LOG_ERR("GP-5 write without response failed: %d", err);
    } else {
        atomic_inc(&sent_packets);
    }
    return err == 0;
}

bool gp5_ble_connected(void)
{
    return atomic_get(&midi_ready) != 0;
}

uint32_t gp5_ble_ready_generation(void)
{
    return (uint32_t)atomic_get(&midi_ready_generation);
}

static uint8_t midi_notify(struct bt_conn *conn, struct bt_gatt_subscribe_params *params,
                           const void *data, uint16_t length)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    if (data == NULL) {
        atomic_clear(&midi_ready);
        if (conn != NULL && !atomic_get(&shutting_down)) {
            LOG_ERR("GP-5 MIDI subscription ended; reconnecting");
            int err = bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
            if (err != 0 && err != -ENOTCONN) {
                LOG_ERR("Cannot disconnect GP-5 after subscription loss: %d", err);
            }
        }
        return BT_GATT_ITER_STOP;
    }
    atomic_inc(&received_packets);
    k_mutex_lock(&link_lock, K_FOREVER);
    struct bt_conn *dest = peripheral == NULL ? NULL : bt_conn_ref(peripheral);
    uint32_t generation = (uint32_t)atomic_get(&midi_generation);
    k_mutex_unlock(&link_lock);
    if (dest == NULL) {
        LOG_WRN("Dropping GP-5 notification without controller");
    } else {
        if (!bt_gatt_is_subscribed(dest, notification_attr(false), BT_GATT_CCC_NOTIFY)) {
            LOG_WRN("Dropping GP-5 notification without MIDI subscription");
        } else if (!notification_enqueue(dest, generation, false, data, length)) {
            LOG_ERR("Cannot queue GP-5 notification");
        }
        bt_conn_unref(dest);
    }
    return BT_GATT_ITER_CONTINUE;
}

static struct bt_gatt_discover_params discover;
static struct bt_gatt_subscribe_params subscription;
static struct bt_gatt_exchange_params mtu_exchange;
static uint16_t service_end;
static uint16_t characteristic_end;
enum discover_step { DISC_SERVICE, DISC_CHAR, DISC_NEXT_CHAR, DISC_CCC };
static enum discover_step discover_step;

static ssize_t diagnostic_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                               void *buffer, uint16_t length, uint16_t offset)
{
    static const char *const phases[] = {
        "offline", "pairing", "mtu", "service", "characteristic",
        "next-characteristic", "ccc", "subscribing", "ready",
    };
    char report[320];
    k_mutex_lock(&link_lock, K_FOREVER);
    unsigned mtu = central == NULL ? 0 : bt_gatt_get_mtu(central);
    unsigned security = central == NULL ? 0 : bt_conn_get_security(central);
    unsigned key_size = central == NULL ? 0 : bt_conn_enc_key_size(central);
    unsigned handle = midi_value_handle;
    bool linked = central != NULL;
    k_mutex_unlock(&link_lock);
    int size = snprintf(report, sizeof(report),
        "phase=%s\nlinked=%u ready=%u boot_to_ready_ms=%ld wake_mask=0x%lx\n"
        "security=%u key_size=%u mtu=%u\n"
        "value_handle=0x%04x ccc_handle=0x%04x\n"
        "sent=%ld received=%ld\nlast_error=%ld disconnect=0x%02lx\n"
        "failure_phase=%s range=0x%04lx-0x%04lx\n",
        phases[atomic_get(&midi_phase)], linked, atomic_get(&midi_ready) != 0,
        (long)atomic_get(&boot_to_ready_ms), (unsigned long)gp5_hardware_wake_mask(),
        security, key_size, mtu, handle,
        subscription.ccc_handle,
        (long)atomic_get(&sent_packets), (long)atomic_get(&received_packets),
        (long)atomic_get(&last_midi_error), (unsigned long)atomic_get(&last_disconnect_reason),
        phases[atomic_get(&last_failure_phase)], (unsigned long)atomic_get(&last_failure_start),
        (unsigned long)atomic_get(&last_failure_end));
    if (size < 0 || size >= sizeof(report)) {
        LOG_ERR("Cannot format MIDI diagnostics");
        return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }
    return bt_gatt_attr_read(conn, attr, buffer, length, offset, report, size);
}

static void discovery_failed(struct bt_conn *conn, const char *reason, int err)
{
    atomic_set(&last_midi_error, err);
    atomic_set(&last_failure_phase, atomic_get(&midi_phase));
    atomic_set(&last_failure_start, discover.start_handle);
    atomic_set(&last_failure_end, discover.end_handle);
    LOG_ERR("GP-5 discovery %s: %d", reason, err);
    int result = bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    if (result != 0) {
        LOG_ERR("Cannot disconnect failed GP-5 link: %d", result);
    }
}

static uint8_t discover_callback(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                  struct bt_gatt_discover_params *params);

static void start_discovery(struct bt_conn *conn, enum discover_step step,
                            uint16_t start, uint16_t end, const struct bt_uuid *uuid,
                            uint8_t type)
{
    if (start > end) {
        discovery_failed(conn, "empty attribute range", -ENOENT);
        return;
    }
    discover_step = step;
    atomic_set(&midi_phase, MIDI_SERVICE + step);
    discover.func = discover_callback;
    discover.start_handle = start;
    discover.end_handle = end;
    discover.uuid = uuid;
    discover.type = type;
    LOG_INF("GP-5 discovery stage %u, handles 0x%04x-0x%04x", step, start, end);
    int err = bt_gatt_discover(conn, &discover);
    if (err != 0) {
        discovery_failed(conn, "request failed", err);
    }
}

static void subscribe_complete(struct bt_conn *conn, uint8_t error,
                               struct bt_gatt_subscribe_params *params)
{
    ARG_UNUSED(params);
    if (error != 0) {
        discovery_failed(conn, "subscription rejected", error);
        return;
    }
    atomic_inc(&midi_ready_generation);
    atomic_set(&midi_ready, 1);
    atomic_set(&midi_phase, MIDI_READY);
    atomic_cas(&boot_to_ready_ms, -1,
               (atomic_val_t)(k_uptime_get_32() - boot_started_at_ms));
    LOG_INF("GP-5 MIDI ready, MTU %u", bt_gatt_get_mtu(conn));
}

static uint8_t discover_callback(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                  struct bt_gatt_discover_params *params)
{
    ARG_UNUSED(params);
    if (attr == NULL) {
        if (discover_step == DISC_NEXT_CHAR) {
            characteristic_end = service_end;
            start_discovery(conn, DISC_CCC, midi_value_handle + 1, characteristic_end,
                            &ccc_uuid.uuid, BT_GATT_DISCOVER_DESCRIPTOR);
        } else {
            discovery_failed(conn, "attribute missing", -ENOENT);
        }
        return BT_GATT_ITER_STOP;
    }
    if (discover_step == DISC_SERVICE) {
        const struct bt_gatt_service_val *service = attr->user_data;
        service_end = service->end_handle;
        start_discovery(conn, DISC_CHAR, attr->handle + 1, service_end,
                        &midi_char_uuid.uuid, BT_GATT_DISCOVER_CHARACTERISTIC);
    } else if (discover_step == DISC_CHAR) {
        const struct bt_gatt_chrc *chrc = attr->user_data;
        if ((chrc->properties & (BT_GATT_CHRC_WRITE_WITHOUT_RESP | BT_GATT_CHRC_NOTIFY)) !=
            (BT_GATT_CHRC_WRITE_WITHOUT_RESP | BT_GATT_CHRC_NOTIFY)) {
            discovery_failed(conn, "MIDI properties unsupported", -ENOTSUP);
            return BT_GATT_ITER_STOP;
        }
        midi_value_handle = chrc->value_handle;
        if (midi_value_handle >= service_end) {
            discovery_failed(conn, "MIDI descriptor missing", -ENOENT);
            return BT_GATT_ITER_STOP;
        }
        start_discovery(conn, DISC_NEXT_CHAR, midi_value_handle + 1, service_end,
                        NULL, BT_GATT_DISCOVER_CHARACTERISTIC);
    } else if (discover_step == DISC_NEXT_CHAR) {
        characteristic_end = attr->handle - 1;
        start_discovery(conn, DISC_CCC, midi_value_handle + 1, characteristic_end,
                        &ccc_uuid.uuid, BT_GATT_DISCOVER_DESCRIPTOR);
    } else {
        memset(&subscription, 0, sizeof(subscription));
        subscription.value_handle = midi_value_handle;
        subscription.ccc_handle = attr->handle;
        subscription.value = BT_GATT_CCC_NOTIFY;
        subscription.notify = midi_notify;
        subscription.subscribe = subscribe_complete;
        atomic_set(&midi_phase, MIDI_SUBSCRIBING);
        atomic_set_bit(subscription.flags, BT_GATT_SUBSCRIBE_FLAG_VOLATILE);
        int err = bt_gatt_subscribe(conn, &subscription);
        if (err != 0) {
            discovery_failed(conn, "subscription failed", err);
        }
    }
    return BT_GATT_ITER_STOP;
}

static void mtu_complete(struct bt_conn *conn, uint8_t error,
                         struct bt_gatt_exchange_params *params)
{
    ARG_UNUSED(params);
    if (error != 0) {
        LOG_ERR("GP-5 MTU exchange failed: %u", error);
    }
    LOG_INF("GP-5 MTU %u; discovering MIDI", bt_gatt_get_mtu(conn));
    start_discovery(conn, DISC_SERVICE, BT_ATT_FIRST_ATTRIBUTE_HANDLE,
                    BT_ATT_LAST_ATTRIBUTE_HANDLE, &midi_service_uuid.uuid,
                    BT_GATT_DISCOVER_PRIMARY);
}

static void security_changed(struct bt_conn *conn, bt_security_t level,
                             enum bt_security_err error)
{
    k_mutex_lock(&link_lock, K_FOREVER);
    bool gp5 = central == conn;
    k_mutex_unlock(&link_lock);
    LOG_INF("%s security level %u, error %u, key size %u",
            gp5 ? "GP-5" : "Controller", level, error, bt_conn_enc_key_size(conn));
    if (!gp5) {
        return;
    }
    if (error != BT_SECURITY_ERR_SUCCESS) {
        atomic_set(&last_midi_error, error);
        LOG_ERR("GP-5 security procedure failed: %u", error);
    }
}

struct scan_candidate {
    bt_addr_le_t address;
    uint32_t updated;
    bool used;
    struct gp5_scan_match match;
};
static struct scan_candidate candidates[8];

static bool scan_data(struct bt_data *data, void *context)
{
    struct scan_candidate *candidate = context;
    gp5_scan_field(&candidate->match, data->type, data->data, data->data_len,
                   midi_service_bytes);
    return true;
}

static void scan_received(const struct bt_le_scan_recv_info *info,
                          struct net_buf_simple *data)
{
    if (atomic_get(&connecting) || atomic_get(&shutting_down)) {
        return;
    }
    uint32_t now = k_uptime_get_32();
    struct scan_candidate *candidate = NULL;
    struct scan_candidate *oldest = &candidates[0];
    for (size_t i = 0; i < ARRAY_SIZE(candidates); ++i) {
        if (candidates[i].used && bt_addr_le_cmp(&candidates[i].address, info->addr) == 0) {
            candidate = &candidates[i];
            break;
        }
        if (!candidates[i].used ||
            (uint32_t)(now - candidates[i].updated) > (uint32_t)(now - oldest->updated)) {
            oldest = &candidates[i];
        }
    }
    if (candidate == NULL) {
        candidate = oldest;
        memset(candidate, 0, sizeof(*candidate));
        bt_addr_le_copy(&candidate->address, info->addr);
        candidate->used = true;
    } else if (now - candidate->updated > 5000) {
        memset(&candidate->match, 0, sizeof(candidate->match));
    }
    candidate->updated = now;
    bool scan_response = (info->adv_props & BT_GAP_ADV_PROP_SCAN_RESPONSE) != 0;
    if (!gp5_scan_begin(&candidate->match, scan_response,
                        (info->adv_props & BT_GAP_ADV_PROP_CONNECTABLE) != 0)) {
        return;
    }
    bt_data_parse(data, scan_data, candidate);
    if (gp5_scan_matches(&candidate->match) &&
        atomic_cas(&connecting, CONNECT_IDLE, CONNECT_CLEAR_KEYS)) {
        bt_addr_le_copy(&pending_address, &candidate->address);
        k_work_reschedule(&connect_work, K_NO_WAIT);
    }
}

static struct bt_le_scan_cb scan_callbacks = { .recv = scan_received };
static const struct bt_le_scan_param scan_params =
    BT_LE_SCAN_PARAM_INIT(BT_LE_SCAN_TYPE_ACTIVE, 0, 155, 107);
static const struct bt_le_conn_param gp5_connection_params =
    BT_LE_CONN_PARAM_INIT(12, 12, 0, 200);
static const struct bt_le_conn_param proxy_connection_params =
    BT_LE_CONN_PARAM_INIT(12, 24, 0, 200);
static const struct bt_data advertisement[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL),
    BT_DATA(BT_DATA_NAME_COMPLETE, proxy_name, sizeof(proxy_name) - 1),
    BT_DATA_BYTES(BT_DATA_UUID16_ALL, BT_UUID_16_ENCODE(0x0808)),
};
static const struct bt_data scan_response[] = {
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, MIDI_SERVICE_UUID),
};
static const struct bt_le_adv_param advertise_params =
    BT_LE_ADV_PARAM_INIT(BT_LE_ADV_OPT_CONN, 1600, 1600, NULL);

static void connect_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (atomic_get(&shutting_down)) {
        atomic_clear(&connecting);
        return;
    }
    int err;
    k_mutex_lock(&link_lock, K_FOREVER);
    bool have_central = central != NULL;
    k_mutex_unlock(&link_lock);
    if (have_central) {
        return;
    }
    if (atomic_get(&connecting) == CONNECT_CLEAR_KEYS) {
        err = bt_le_scan_stop();
        if (err != 0 && err != -EALREADY) {
            LOG_ERR("Cannot stop scan before connection: %d", err);
            atomic_clear(&connecting);
            k_work_reschedule(&links_work, K_MSEC(250));
            return;
        }
        atomic_clear(&scanning);
        /* Clear only this peer: unpairing an active browser would disconnect it. */
        err = bt_unpair(BT_ID_DEFAULT, &pending_address);
        if (err != 0) {
            LOG_ERR("Cannot clear GP-5 keys: %d", err);
            atomic_clear(&connecting);
            k_work_reschedule(&links_work, K_MSEC(250));
            return;
        }
        LOG_INF("GP-5 keys cleared; connecting");
        atomic_set(&connecting, CONNECT_CREATE);
    }
    k_mutex_lock(&link_lock, K_FOREVER);
    if (central == NULL) {
        const struct bt_conn_le_create_param create = {
            .options = BT_CONN_LE_OPT_NONE,
            .interval = 155,
            .window = 107,
            .timeout = 500,
        };
        LOG_INF("GP-5 connecting: interval 15 ms, supervision timeout 2 s");
        err = bt_conn_le_create(&pending_address, &create, &gp5_connection_params, &central);
    } else {
        err = -EALREADY;
    }
    k_mutex_unlock(&link_lock);
    if (err != 0) {
        atomic_clear(&connecting);
        LOG_ERR("GP-5 connection initiation failed: %d", err);
        k_work_reschedule(&links_work, K_MSEC(250));
    }
}

static void links_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (atomic_get(&shutting_down)) {
        return;
    }
    k_mutex_lock(&link_lock, K_FOREVER);
    bool need_scan = central == NULL && !atomic_get(&connecting);
    bool need_adv = peripheral == NULL;
    k_mutex_unlock(&link_lock);
    bool retry = false;
    if (need_adv) {
        int err = bt_le_adv_start(&advertise_params, advertisement, ARRAY_SIZE(advertisement),
                                  scan_response, ARRAY_SIZE(scan_response));
        if (err != 0 && err != -EALREADY) {
            LOG_ERR("Advertising start failed: %d", err);
            retry = true;
        }
    }
    if (need_scan && !atomic_get(&scanning)) {
        memset(candidates, 0, sizeof(candidates));
        int err = bt_le_scan_start(&scan_params, NULL);
        if (err != 0 && err != -EALREADY) {
            LOG_ERR("GP-5 scan start failed: %d", err);
            retry = true;
        } else {
            atomic_set(&scanning, 1);
        }
    }
    if (retry) {
        k_work_reschedule(&links_work, K_SECONDS(1));
    }
}

static void connected(struct bt_conn *conn, uint8_t error)
{
    if (atomic_get(&shutting_down) && error == 0) {
        int err = bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        if (err != 0 && err != -ENOTCONN) {
            LOG_ERR("Cannot disconnect link during shutdown: %d", err);
        }
        return;
    }
    struct bt_conn_info info;
    int err = bt_conn_get_info(conn, &info);
    if (err != 0) {
        LOG_ERR("Cannot identify connection: %d", err);
        return;
    }
    if (info.role == BT_CONN_ROLE_CENTRAL) {
        atomic_clear(&connecting);
        if (error != 0) {
            LOG_ERR("GP-5 connection failed: %u", error);
            k_mutex_lock(&link_lock, K_FOREVER);
            if (central == conn) {
                atomic_clear(&connecting);
                bt_conn_unref(central);
                central = NULL;
            }
            k_mutex_unlock(&link_lock);
            if (!atomic_get(&shutting_down)) {
                k_work_reschedule(&links_work, K_MSEC(250));
            }
            return;
        }
        LOG_INF("GP-5 connected; exchanging MTU before discovery");
        atomic_set(&midi_phase, MIDI_MTU);
        mtu_exchange.func = mtu_complete;
        err = bt_gatt_exchange_mtu(conn, &mtu_exchange);
        if (err != 0) {
            LOG_ERR("GP-5 MTU exchange could not start: %d", err);
            mtu_complete(conn, BT_ATT_ERR_UNLIKELY, &mtu_exchange);
        }
    } else if (error == 0) {
        k_mutex_lock(&link_lock, K_FOREVER);
        if (peripheral == NULL) {
            peripheral = bt_conn_ref(conn);
            atomic_inc(&midi_generation);
            atomic_inc(&config_generation);
        }
        k_mutex_unlock(&link_lock);
        err = bt_conn_le_param_update(conn, &proxy_connection_params);
        if (err != 0) {
            LOG_WRN("Controller parameter update failed: %d", err);
        }
    } else {
        LOG_ERR("Controller connection failed: %u", error);
        k_work_reschedule(&links_work, K_MSEC(250));
    }
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    k_mutex_lock(&link_lock, K_FOREVER);
    LOG_INF("%s disconnected, reason 0x%02x", central == conn ? "GP-5" : "Controller", reason);
    if (central == conn) {
        atomic_set(&last_disconnect_reason, reason);
        atomic_set(&midi_phase, MIDI_OFFLINE);
        atomic_clear(&midi_ready);
        midi_value_handle = 0;
        bt_conn_unref(central);
        central = NULL;
    }
    if (peripheral == conn) {
        atomic_inc(&midi_generation);
        atomic_inc(&config_generation);
        bt_conn_unref(peripheral);
        peripheral = NULL;
    }
    k_mutex_unlock(&link_lock);
    if (!atomic_get(&shutting_down)) {
        k_work_reschedule(&links_work, K_MSEC(250));
    }
}

static bool parameter_request(struct bt_conn *conn, struct bt_le_conn_param *param)
{
    k_mutex_lock(&link_lock, K_FOREVER);
    bool gp5 = conn == central;
    k_mutex_unlock(&link_lock);
    return !gp5 || (param->timeout >= 100 && param->interval_min <= 320);
}

BT_CONN_CB_DEFINE(connection_callbacks) = {
    .connected = connected,
    .disconnected = disconnected,
    .le_param_req = parameter_request,
    .security_changed = security_changed,
};

int gp5_ble_start(uint32_t start_time_ms)
{
    boot_started_at_ms = start_time_ms;
    atomic_set(&boot_to_ready_ms, -1);
    int err = bt_enable(NULL);
    if (err != 0) {
        LOG_ERR("Bluetooth initialization failed: %d", err);
        return err;
    }
    err = bt_le_scan_cb_register(&scan_callbacks);
    if (err != 0) {
        LOG_ERR("Scan callback registration failed: %d", err);
        return err;
    }
    k_work_reschedule(&links_work, K_NO_WAIT);
    return 0;
}

void gp5_ble_stop(void)
{
    atomic_set(&shutting_down, 1);
    struct k_work_sync sync;
    k_work_cancel_delayable_sync(&links_work, &sync);
    k_work_cancel_delayable_sync(&connect_work, &sync);
    k_work_cancel_delayable_sync(&notify_work, &sync);
    int err = bt_le_scan_stop();
    if (err != 0 && err != -EALREADY) {
        LOG_ERR("Scan stop failed: %d", err);
    }
    err = bt_le_adv_stop();
    if (err != 0 && err != -EALREADY) {
        LOG_ERR("Advertising stop failed: %d", err);
    }
    k_mutex_lock(&link_lock, K_FOREVER);
    struct bt_conn *gp5 = central == NULL ? NULL : bt_conn_ref(central);
    struct bt_conn *controller = peripheral == NULL ? NULL : bt_conn_ref(peripheral);
    k_mutex_unlock(&link_lock);
    if (gp5 != NULL) {
        err = bt_conn_disconnect(gp5, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        if (err != 0 && err != -ENOTCONN) {
            LOG_ERR("GP-5 disconnect failed: %d", err);
        }
        bt_conn_unref(gp5);
    }
    if (controller != NULL) {
        err = bt_conn_disconnect(controller, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        if (err != 0 && err != -ENOTCONN) {
            LOG_ERR("Controller disconnect failed: %d", err);
        }
        bt_conn_unref(controller);
    }
}
