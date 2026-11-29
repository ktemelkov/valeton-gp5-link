#include "gp5_current_state.h"

#include <string.h>

#define GP5_PRESET_COUNT 100U

void gp5_current_state_init(struct gp5_current_state *state, uint32_t generation)
{
    if (state == NULL) {
        return;
    }

    memset(state, 0, sizeof(*state));
    state->generation = generation;
}

bool gp5_current_state_diagnostics(struct gp5_current_state *state,
                                   uint32_t generation, bool valid,
                                   bool linked, bool ready, bool *became_ready)
{
    if (state == NULL || generation != state->generation) {
        return false;
    }
    if (became_ready != NULL) {
        *became_ready = false;
    }

    if (!valid) {
        state->diagnostics_known = false;
        state->pedal_ready = false;
        state->current_index_known = false;
        state->pending_index_known = false;
        return true;
    }

    bool was_diagnostics_known = state->diagnostics_known;
    bool was_ready = state->pedal_ready;
    state->diagnostics_known = true;

    if (!linked || !ready) {
        state->pedal_ready = false;
        state->current_index_known = false;
        state->pending_index_known = false;
        return true;
    }

    state->pedal_ready = true;
    if (!was_ready) {
        if (!was_diagnostics_known && state->pending_index_known) {
            state->current_index = state->pending_index;
            state->current_index_known = true;
            state->pending_index_known = false;
        }
        if (became_ready != NULL) {
            *became_ready = true;
        }
    }
    return true;
}

bool gp5_current_state_preset_response(struct gp5_current_state *state,
                                       uint32_t generation, uint8_t index)
{
    if (state == NULL || generation != state->generation ||
        index >= GP5_PRESET_COUNT) {
        return false;
    }

    if (state->pedal_ready) {
        state->current_index = index;
        state->current_index_known = true;
        state->pending_index_known = false;
        return true;
    }

    if (!state->diagnostics_known) {
        state->pending_index = index;
        state->pending_index_known = true;
        return true;
    }

    return false;
}

enum gp5_retry_decision gp5_retry_decide(uint32_t now, uint32_t deadline,
                                         uint8_t attempts, uint8_t max_attempts)
{
    if ((int32_t)(now - deadline) < 0) {
        return GP5_RETRY_WAIT;
    }
    return attempts < max_attempts ? GP5_RETRY_NOW : GP5_RETRY_EXHAUSTED;
}
