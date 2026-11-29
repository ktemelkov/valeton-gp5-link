#ifndef GP5_PRESENTATION_H
#define GP5_PRESENTATION_H

#include <stdbool.h>
#include <stdint.h>

enum gp5_presentation_mode {
    GP5_PRESENT_STATUS,
    GP5_PRESENT_NAME,
    GP5_PRESENT_DOTS,
    GP5_PRESENT_BLANK,
};

enum gp5_presentation_mode gp5_presentation_select(
    bool operational, bool name_available, bool controller_refreshing,
    uint32_t now_ms, uint32_t refresh_started_ms);

#endif
