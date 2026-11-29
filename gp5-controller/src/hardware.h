#ifndef GP5_HARDWARE_H
#define GP5_HARDWARE_H

#include "button.h"

#include <stdbool.h>

int gp5_hardware_init(void);
int gp5_hardware_poll(struct gp5_button_events *events);
bool gp5_hardware_wake_pending(void);
uint32_t gp5_hardware_wake_mask(void);
void gp5_hardware_suppress(unsigned button);
void gp5_hardware_led_toggle(void);
/* Call with interrupts locked, immediately before System OFF. */
int gp5_hardware_prepare_sleep(void);

#endif
