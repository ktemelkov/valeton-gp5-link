#include "../src/button.h"

#include <assert.h>
#include <stdio.h>
#include <stdint.h>

int main(void)
{
    struct gp5_button button;
    gp5_button_init(&button, 1, 0);
    gp5_button_edge(&button, 0, 100);
    gp5_button_edge(&button, 1, 110);
    gp5_button_edge(&button, 0, 120);
    assert(gp5_button_poll(&button, 154) == GP5_BUTTON_NO_CHANGE);
    assert(gp5_button_poll(&button, 155) == GP5_BUTTON_PRESS);
    assert(gp5_button_poll(&button, 1420) == GP5_BUTTON_NO_CHANGE);
    assert(gp5_button_poll(&button, 1421) == GP5_BUTTON_HOLD);
    gp5_button_edge(&button, 1, 1430);
    assert(gp5_button_poll(&button, 1465) == GP5_BUTTON_NO_CHANGE);
    assert(button.state == GP5_BUTTON_RELEASED);

    gp5_button_edge(&button, 0, UINT32_MAX - 20);
    assert(gp5_button_poll(&button, 14) == GP5_BUTTON_PRESS);
    gp5_button_edge(&button, 1, 20);
    assert(gp5_button_poll(&button, 55) == GP5_BUTTON_RELEASE);

    gp5_button_init(&button, 0, 200);
    assert(gp5_button_poll(&button, 1501) == GP5_BUTTON_HOLD);

    gp5_button_init_wake(&button, 1, 200);
    assert(gp5_button_poll(&button, 234) == GP5_BUTTON_NO_CHANGE);
    assert(gp5_button_poll(&button, 235) == GP5_BUTTON_RELEASE);
    assert(gp5_button_poll(&button, 255) == GP5_BUTTON_NO_CHANGE);
    gp5_button_init_wake(&button, 0, 200);
    assert(gp5_button_poll(&button, 1501) == GP5_BUTTON_HOLD);
    gp5_button_edge(&button, 1, 1510);
    assert(gp5_button_poll(&button, 1545) == GP5_BUTTON_NO_CHANGE);

    gp5_button_init(&button, 1, 0);
    gp5_button_edge(&button, 0, 100);
    assert(gp5_button_poll(&button, 140) == GP5_BUTTON_PRESS);
    gp5_button_edge(&button, 1, 700);
    assert(gp5_button_poll(&button, 740) == GP5_BUTTON_RELEASE);
    gp5_button_edge(&button, 0, 1000);
    assert(gp5_button_poll(&button, 1020) == GP5_BUTTON_NO_CHANGE);
    assert(gp5_button_poll(&button, 1030) == GP5_BUTTON_NO_CHANGE);
    gp5_button_edge(&button, 1, 1050);
    assert(gp5_button_poll(&button, 1090) == GP5_BUTTON_RELEASE);
    assert(gp5_button_poll(&button, 2400) == GP5_BUTTON_NO_CHANGE);

    gp5_button_init(&button, 1, 0);
    gp5_button_edge(&button, 0, 100);
    assert(gp5_button_poll(&button, 140) == GP5_BUTTON_PRESS);
    gp5_button_edge(&button, 0, 1000);
    assert(gp5_button_poll(&button, 1400) == GP5_BUTTON_NO_CHANGE);
    assert(gp5_button_poll(&button, 1401) == GP5_BUTTON_HOLD);

    gp5_button_init(&button, 1, 0);
    gp5_button_edge(&button, 0, 100);
    assert(gp5_button_poll(&button, 140) == GP5_BUTTON_PRESS);
    /* Reconcile a release whose interrupt was missed. */
    gp5_button_edge(&button, 1, 700);
    assert(gp5_button_poll(&button, 735) == GP5_BUTTON_RELEASE);
    assert(gp5_button_poll(&button, 1500) == GP5_BUTTON_NO_CHANGE);
    gp5_button_edge(&button, 0, 1600);
    assert(gp5_button_poll(&button, 1640) == GP5_BUTTON_PRESS);
    gp5_button_edge(&button, 1, 1650);
    assert(gp5_button_poll(&button, 1690) == GP5_BUTTON_RELEASE);

    gp5_button_init(&button, 1, 0);
    gp5_button_edge(&button, 0, 100);
    gp5_button_edge(&button, 1, 134);
    assert(gp5_button_poll(&button, 169) == GP5_BUTTON_NO_CHANGE);

    struct gp5_button_events events = {0};
    struct gp5_button_actions actions = gp5_button_actions(&events);
    assert(actions.count == 0 && actions.suppress_mask == 0);
    events.top = GP5_BUTTON_RELEASE;
    actions = gp5_button_actions(&events);
    assert(actions.count == 1 && actions.actions[0] == GP5_NEXT_PRESET);
    events.bottom_state = GP5_BUTTON_PRESSED;
    actions = gp5_button_actions(&events);
    assert(actions.count == 1 && actions.actions[0] == GP5_EXTENDED_3);
    assert(actions.suppress_mask == 2);
    events.top = GP5_BUTTON_NO_CHANGE;
    events.bottom = GP5_BUTTON_RELEASE;
    events.top_state = GP5_BUTTON_RELEASED;
    actions = gp5_button_actions(&events);
    assert(actions.count == 1 && actions.actions[0] == GP5_NEXT_GROUP);
    events.top_state = GP5_BUTTON_PRESSED;
    actions = gp5_button_actions(&events);
    assert(actions.count == 1 && actions.actions[0] == GP5_EXTENDED_4);
    assert(actions.suppress_mask == 1);
    events.top = GP5_BUTTON_HOLD;
    events.bottom = GP5_BUTTON_HOLD;
    actions = gp5_button_actions(&events);
    assert(actions.count == 2 && actions.actions[0] == GP5_EXTENDED_2);
    assert(actions.actions[1] == GP5_EXTENDED_1 && actions.suppress_mask == 0);
    events.top = GP5_BUTTON_RELEASE;
    events.bottom = GP5_BUTTON_HOLD;
    events.bottom_state = GP5_BUTTON_LONG_PRESSED;
    actions = gp5_button_actions(&events);
    assert(actions.count == 2 && actions.actions[0] == GP5_EXTENDED_3);
    assert(actions.actions[1] == GP5_EXTENDED_1 && actions.suppress_mask == 2);
    puts("PASS: button debounce, hold, combinations, suppression and clock wrap");
    return 0;
}
