#include "gp5_presentation.h"

#define BLINK_HALF_PERIOD_MS 400U

enum gp5_presentation_mode gp5_presentation_select(
    bool operational, bool name_available, bool controller_refreshing,
    uint32_t now_ms, uint32_t refresh_started_ms)
{
    if (!operational) {
        return GP5_PRESENT_STATUS;
    }
    if (controller_refreshing) {
        return ((now_ms - refresh_started_ms) / BLINK_HALF_PERIOD_MS) % 2U == 0U
                   ? GP5_PRESENT_DOTS
                   : GP5_PRESENT_BLANK;
    }
    return name_available ? GP5_PRESENT_NAME : GP5_PRESENT_STATUS;
}
