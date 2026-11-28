#ifndef GP5_BLE_PROXY_H
#define GP5_BLE_PROXY_H

#include "preset.h"

int gp5_ble_start(uint32_t boot_started_at_ms);
bool gp5_ble_connected(void);
uint32_t gp5_ble_ready_generation(void);
bool gp5_ble_send(const uint8_t *data, size_t length);
void gp5_ble_process_api(struct gp5_presets *presets);
void gp5_ble_stop(void);

#endif
