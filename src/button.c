#include "button.h"

void gp5_button_init(struct gp5_button *button, uint8_t level, uint32_t now_ms)
{
    button->level = level;
    button->last_edge_ms = level == 0 ? now_ms : 0;
    button->state = level == 0 ? GP5_BUTTON_PRESSED : GP5_BUTTON_RELEASED;
}

void gp5_button_init_wake(struct gp5_button *button, uint8_t level, uint32_t now_ms)
{
    gp5_button_init(button, 0, now_ms);
    gp5_button_edge(button, level, now_ms);
}

void gp5_button_edge(struct gp5_button *button, uint8_t level, uint32_t now_ms)
{
    if (level == button->level) {
        return;
    }
    /* A stable press may start and end between debounce polls. */
    if (button->level == 0 && button->state == GP5_BUTTON_RELEASED &&
        now_ms - button->last_edge_ms >= 35) {
        button->state = GP5_BUTTON_PRESSED;
    }
    button->level = level;
    button->last_edge_ms = now_ms;
}

enum gp5_button_event gp5_button_poll(struct gp5_button *button, uint32_t now_ms)
{
    uint32_t elapsed = now_ms - button->last_edge_ms;
    if (elapsed < 35) {
        return GP5_BUTTON_NO_CHANGE;
    }

    if (button->level == 0 && button->state == GP5_BUTTON_RELEASED) {
        button->state = GP5_BUTTON_PRESSED;
        return GP5_BUTTON_PRESS;
    }
    if (button->level != 0 && button->state != GP5_BUTTON_RELEASED) {
        enum gp5_button_event event = button->state == GP5_BUTTON_LONG_PRESSED
                                          ? GP5_BUTTON_NO_CHANGE
                                          : GP5_BUTTON_RELEASE;
        button->state = GP5_BUTTON_RELEASED;
        return event;
    }
    if (button->level == 0 && elapsed > 1300 &&
        button->state != GP5_BUTTON_LONG_PRESSED) {
        button->state = GP5_BUTTON_LONG_PRESSED;
        return GP5_BUTTON_HOLD;
    }
    return GP5_BUTTON_NO_CHANGE;
}

struct gp5_button_actions gp5_button_actions(const struct gp5_button_events *events)
{
    struct gp5_button_actions result = {0};
    if (events->top == GP5_BUTTON_RELEASE) {
        if (events->bottom_state != GP5_BUTTON_RELEASED) {
            result.actions[result.count++] = GP5_EXTENDED_3;
            result.suppress_mask |= 1U << 1;
        } else {
            result.actions[result.count++] = GP5_NEXT_PRESET;
        }
    }
    if (events->bottom == GP5_BUTTON_RELEASE) {
        if (events->top_state != GP5_BUTTON_RELEASED) {
            result.actions[result.count++] = GP5_EXTENDED_4;
            result.suppress_mask |= 1U;
        } else {
            result.actions[result.count++] = GP5_NEXT_GROUP;
        }
    }
    if (events->top == GP5_BUTTON_HOLD) {
        result.actions[result.count++] = GP5_EXTENDED_2;
    }
    if (events->bottom == GP5_BUTTON_HOLD) {
        result.actions[result.count++] = GP5_EXTENDED_1;
    }
    return result;
}
