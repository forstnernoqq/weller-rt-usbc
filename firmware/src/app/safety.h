#ifndef SAFETY_H
#define SAFETY_H
#include <stdint.h>
#include <stdbool.h>

/* Fast safety checks, run once per control frame in the control ISR (§5.6). */
typedef struct {
    int32_t  temp_cdeg;        /* tip temperature (valid only if sample_valid) */
    uint16_t raw16;
    uint8_t  tc_flags;
    bool     sample_valid;     /* plausible: VDDA ok and not over-range */
    uint16_t vdda_mv;
    uint16_t duty_pm;          /* duty that was applied during the frame that just ended */
    bool     heating;          /* the heater was allowed and running */
    int32_t  setpoint_cdeg;
    int32_t  tip_tmax_cdeg;
    uint16_t vh_mv;            /* heater supply after Q3 (v2) */
    uint16_t out_mv;           /* heater output node, sampled in the measurement hole where Q2 is off */
    bool     q3_settled;       /* Q3 on for >= Q3_SETTLE_MS */
} safety_in_t;

/* Returns true if the heater must be forced off now. Raises the faults itself. */
bool safety_fast(const safety_in_t *in);
void safety_reset(void);

/* Over-temperature cut-off: min(tip t_max + 40 K, 500 C), in 0.01 C. */
int32_t safety_t_cut_cdeg(int32_t tip_tmax_cdeg);

/* Slow checks from the main loop: MCU temperature (E07) and the control heartbeat (E08). */
void safety_slow(uint32_t now_ms, int32_t mcu_temp_cdeg, uint32_t control_frames, bool control_expected);
#endif
