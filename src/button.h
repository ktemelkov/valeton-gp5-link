#ifndef GP5_BUTTON_H
#define GP5_BUTTON_H

#include <stdint.h>

enum gp5_button_state {
    GP5_BUTTON_RELEASED,
    GP5_BUTTON_PRESSED,
    GP5_BUTTON_LONG_PRESSED
};

enum gp5_button_event {
    GP5_BUTTON_NO_CHANGE,
    GP5_BUTTON_PRESS,
    GP5_BUTTON_RELEASE,
    GP5_BUTTON_HOLD
};

struct gp5_button {
    uint32_t last_edge_ms;
    uint8_t level;
    enum gp5_button_state state;
};

struct gp5_button_events {
    enum gp5_button_event top;
    enum gp5_button_event bottom;
    enum gp5_button_state top_state;
    enum gp5_button_state bottom_state;
};

enum gp5_action {
    GP5_NEXT_PRESET,
    GP5_NEXT_GROUP,
    GP5_EXTENDED_1,
    GP5_EXTENDED_2,
    GP5_EXTENDED_3,
    GP5_EXTENDED_4
};

struct gp5_button_actions {
    enum gp5_action actions[4];
    unsigned count;
    unsigned suppress_mask;
};

void gp5_button_init(struct gp5_button *button, uint8_t level, uint32_t now_ms);
void gp5_button_init_wake(struct gp5_button *button, uint8_t level, uint32_t now_ms);
void gp5_button_edge(struct gp5_button *button, uint8_t level, uint32_t now_ms);
enum gp5_button_event gp5_button_poll(struct gp5_button *button, uint32_t now_ms);
struct gp5_button_actions gp5_button_actions(const struct gp5_button_events *events);

#endif
