#include "ble_proxy.h"
#include "hardware.h"
#include "preset.h"
#include "storage.h"

#include <zephyr/kernel.h>
#include <zephyr/irq.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/poweroff.h>

LOG_MODULE_REGISTER(gp5_main, LOG_LEVEL_INF);

#define INACTIVITY_MS (15U * 60U * 1000U)

static bool send_preset(bool valid, const uint8_t packet[GP5_PACKET_SIZE])
{
    if (!valid) {
        LOG_ERR("Preset navigation did not produce a packet");
        return false;
    } else if (!gp5_ble_send(packet, GP5_PACKET_SIZE)) {
        LOG_ERR("Could not send preset");
        return false;
    }
    return true;
}

int main(void)
{
    uint32_t boot_started_at_ms = k_uptime_get_32();

    struct gp5_presets presets;    
    gp5_presets_init(&presets);
    
    int err = gp5_storage_init(&presets);
    
    if (err == 0) {
        err = gp5_hardware_init();
    }
    
    if (err == 0) {
        err = gp5_ble_start(boot_started_at_ms);
    }
    
    if (err != 0) {
        LOG_ERR("Initialization failed: %d; firmware halted", err);
        return err;
    }

    uint32_t last_activity = k_uptime_get_32();
    uint32_t applied_generation = 0;
    uint32_t last_apply_attempt = 0;
    bool apply_retry = false;
    
    for (;;) {
        gp5_ble_process_api(&presets);

        if (k_uptime_get_32() - last_activity >= INACTIVITY_MS) {
            err = gp5_storage_save_selection(&presets);
            if (err != 0) {
                LOG_ERR("Cannot save selection before System OFF: %d", err);
                return err;
            }
            gp5_ble_stop();
            k_sleep(K_MSEC(20));

            unsigned int key = irq_lock();
            err = gp5_hardware_prepare_sleep();

            if (err != 0) {
                irq_unlock(key);

                LOG_ERR("Cannot enter System OFF: %d", err);
                return err;
            }

            sys_poweroff();
        }

        bool connected = gp5_ble_connected();
        uint32_t generation = gp5_ble_ready_generation();
        
        struct gp5_button_events events;
        uint8_t packet[GP5_PACKET_SIZE];

        err = gp5_hardware_poll(&events);
        if (err != 0) {
            LOG_ERR("Cannot sample buttons: %d", err);
            return err;
        }

        struct gp5_button_actions actions = gp5_button_actions(&events);

        if (actions.suppress_mask & 1U) {
            gp5_hardware_suppress(0);
        }

        if (actions.suppress_mask & 2U) {
            gp5_hardware_suppress(1);
        }

        for (unsigned i = 0; i < actions.count; ++i) {
            gp5_hardware_led_toggle();

            bool valid;
            last_activity = k_uptime_get_32();

            switch (actions.actions[i]) {
            case GP5_NEXT_PRESET:
                valid = gp5_next_preset(&presets, packet);
                break;
            case GP5_NEXT_GROUP:
                valid = gp5_next_group(&presets, packet);
                break;
            case GP5_EXTENDED_1:
            case GP5_EXTENDED_2:
            case GP5_EXTENDED_3:
            case GP5_EXTENDED_4:
                valid = gp5_extended_group(&presets, actions.actions[i] - GP5_EXTENDED_1,
                                            packet);
                break;
            default:
                LOG_ERR("Invalid button action: %d", actions.actions[i]);
                continue;
            }

            if (connected) {
                if (send_preset(valid, packet)) {
                    applied_generation = generation;
                    apply_retry = false;
                }
            }
        }

        if (connected && generation != applied_generation && !gp5_hardware_wake_pending() &&
            (!apply_retry || k_uptime_get_32() - last_apply_attempt >= 250U)) {
            uint8_t current[GP5_PACKET_SIZE];
            last_apply_attempt = k_uptime_get_32();
            apply_retry = true;
            if (!gp5_current_preset(&presets, current)) {
                LOG_ERR("Current selection does not resolve to a preset");
            } else if (gp5_ble_send(current, sizeof(current))) {
                applied_generation = generation;
                apply_retry = false;
            }
        }

        k_sleep(K_MSEC(20));
    }
}
