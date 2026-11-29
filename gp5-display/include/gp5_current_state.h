#ifndef GP5_CURRENT_STATE_H
#define GP5_CURRENT_STATE_H

#include <stdbool.h>
#include <stdint.h>

struct gp5_current_state {
    uint32_t generation;
    bool diagnostics_known;
    bool pedal_ready;
    bool current_index_known;
    uint8_t current_index;
    bool pending_index_known;
    uint8_t pending_index;
};

enum gp5_retry_decision {
    GP5_RETRY_WAIT,
    GP5_RETRY_NOW,
    GP5_RETRY_EXHAUSTED,
};

void gp5_current_state_init(struct gp5_current_state *state, uint32_t generation);
bool gp5_current_state_diagnostics(struct gp5_current_state *state,
                                   uint32_t generation, bool valid,
                                   bool linked, bool ready, bool *became_ready);
bool gp5_current_state_preset_response(struct gp5_current_state *state,
                                       uint32_t generation, uint8_t index);
enum gp5_retry_decision gp5_retry_decide(uint32_t now, uint32_t deadline,
                                         uint8_t attempts, uint8_t max_attempts);

#endif
