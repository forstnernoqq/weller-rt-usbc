#include "quiet.h"
#include "heater.h"
#include "../bsp/tim_frame.h"

#define MARGIN_US 300u

bool quiet_allows(uint32_t dur_us)
{
    const heater_timing_t *t = heater_timing();
    if (t->frame_us == 0) return true;
    const uint32_t phase = frame_phase_us();
    if (phase + dur_us + MARGIN_US <= t->t_meas_us) return true;                 /* finishes before the window */
    if (phase >= t->t_meas_us + t->burst_us + MARGIN_US) return true;            /* starts after the window */
    return false;
}
