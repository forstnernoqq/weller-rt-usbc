#include "safety.h"
#include "../config.h"
#include "../drv/heater.h"
#include "../svc/fault.h"
#include "../lib/fixed.h"

#define STEP_LIMIT_CDEG   20000   /* 200 K between frames is not physical */
#define OVERTEMP_HOLD_MS   1000u
#define OVERTEMP_IMMEDIATE 3000   /* +30 K above the cut: no delay */
#define OVERTEMP_WATCH_MS 10000u  /* E01 stays armed this long after the heater was last active (§5.6) */
#define NOHEAT_DUTY_PM      400
#define NOHEAT_MS          5000u
#define NOHEAT_RISE_CDEG    200   /* 2 K */
#define NOHEAT_BELOW_SP    1000   /* only while 10 K or more below the setpoint */
#define VALID_CLEAR_MS     2000u
#define INVALID_FAULT_MS   1000u
#define VDDA_FAULT_MS      1000u
#define STUCK_FRAMES          2u   /* OUT high in the hole this many frames in a row: Q2 is shorted (E09) */
#define STUCK_MIN_VH_MV    4000u

static uint32_t g_watch_ms, g_over_ms, g_noheat_ms, g_valid_ms, g_invalid_ms, g_vdda_bad_ms, g_vdda_ok_ms;
static uint8_t g_overrange_frames;
static bool g_prev_valid, g_gradual;
static int32_t g_prev_temp, g_noheat_t0;
static bool g_noheat_active;
static uint8_t g_stuck_frames;

void safety_reset(void)
{
    g_watch_ms = g_over_ms = g_noheat_ms = g_valid_ms = g_invalid_ms = g_vdda_bad_ms = g_vdda_ok_ms = 0;
    g_overrange_frames = 0;
    g_prev_valid = g_gradual = false;
    g_prev_temp = g_noheat_t0 = 0;
    g_noheat_active = false;
    g_stuck_frames = 0;
}

int32_t safety_t_cut_cdeg(int32_t tip_tmax_cdeg)
{
    return min_i32(tip_tmax_cdeg + 4000, T_ABS_MAX_C * 100);
}

bool safety_fast(const safety_in_t *in)
{
    const uint32_t dt = FRAME_MS;
    bool off = false;

    /* E06: VDDA out of range (the ADC reading cannot be trusted either) */
    if (in->vdda_mv < VDDA_MIN_MV || in->vdda_mv > VDDA_MAX_MV) {
        g_vdda_ok_ms = 0;
        g_vdda_bad_ms += dt;
        if (g_vdda_bad_ms >= VDDA_FAULT_MS) fault_raise(FAULT_E06_VDDA);
    } else {
        g_vdda_bad_ms = 0;
        if (fault_active_mask() & (1u << FAULT_E06_VDDA)) {
            g_vdda_ok_ms += dt;
            if (g_vdda_ok_ms >= VDDA_FAULT_MS) { fault_clear(FAULT_E06_VDDA); g_vdda_ok_ms = 0; }
        }
    }

    /* sensor range (E04 when it climbs into over-range, E02 when it jumps) — only while heating */
    const bool over = (in->tc_flags & 0x01u) != 0;
    if (over) {
        if (g_overrange_frames < 255) g_overrange_frames++;
        if (g_overrange_frames >= 3 && in->heating) {
            if (g_gradual) fault_raise(FAULT_E04_OVERRANGE); else fault_raise(FAULT_E02_SENSOR);
        }
        g_valid_ms = 0;
    } else {
        /* remember whether we approached full scale (a saturating tip) or not (a lost tip) */
        g_gradual = in->raw16 >= (uint16_t)(ADC_OVS_FULL * 85u / 100u);
        g_overrange_frames = 0;
    }

    /* implausible step between two valid frames */
    if (in->sample_valid) {
        if (g_prev_valid && abs_i32(in->temp_cdeg - g_prev_temp) > STEP_LIMIT_CDEG && in->heating) {
            fault_raise(FAULT_E02_SENSOR);
            g_valid_ms = 0;
        }
        g_prev_valid = true;
        g_prev_temp = in->temp_cdeg;
        g_invalid_ms = 0;
        if (!over) {
            g_valid_ms += dt;
            if (g_valid_ms >= VALID_CLEAR_MS && (fault_active_mask() & (1u << FAULT_E02_SENSOR))) {
                fault_clear(FAULT_E02_SENSOR);
            }
        }
    } else {
        g_prev_valid = false;
        g_invalid_ms += dt;
        if (g_invalid_ms >= INVALID_FAULT_MS && in->heating) fault_raise(FAULT_E02_SENSOR);
    }

    /* E01: over-temperature. It exists to cut the heater, so it is armed only while the heater is allowed/active and for
     * OVERTEMP_WATCH_MS afterwards. With the heater idle an absurd reading is not a hazard to act on: with no tip plugged in
     * the OPA376 input floats and can drift to any value (hardware finding 2026-11-17). */
    if (in->heating || in->duty_pm > 0) g_watch_ms = OVERTEMP_WATCH_MS;
    else if (g_watch_ms > dt) g_watch_ms -= dt;
    else g_watch_ms = 0;

    if (in->sample_valid && g_watch_ms > 0) {
        const int32_t t_cut = safety_t_cut_cdeg(in->tip_tmax_cdeg);
        if (in->temp_cdeg > t_cut + OVERTEMP_IMMEDIATE) {
            fault_raise(FAULT_E01_OVERTEMP);
        } else if (in->temp_cdeg > t_cut) {
            g_over_ms += dt;
            if (g_over_ms >= OVERTEMP_HOLD_MS) fault_raise(FAULT_E01_OVERTEMP);
        } else {
            g_over_ms = 0;
        }
    } else {
        g_over_ms = 0;
    }

    /* E03: no temperature rise although the heater is on at a high duty and we are far below the setpoint */
    if (in->heating && in->sample_valid && in->duty_pm >= NOHEAT_DUTY_PM &&
        in->temp_cdeg < in->setpoint_cdeg - NOHEAT_BELOW_SP) {
        if (!g_noheat_active) { g_noheat_active = true; g_noheat_t0 = in->temp_cdeg; g_noheat_ms = 0; }
        g_noheat_ms += dt;
        if (in->temp_cdeg - g_noheat_t0 >= NOHEAT_RISE_CDEG) { g_noheat_t0 = in->temp_cdeg; g_noheat_ms = 0; }
        else if (g_noheat_ms >= NOHEAT_MS) fault_raise(FAULT_E03_NOHEAT);
    } else {
        g_noheat_active = false;
        g_noheat_ms = 0;
    }

    /* E09: Q2 (the heater FET) conducts although its gate is driven off: the measurement hole is the only place where the output
     * must be at 0 V. Q3 is opened at once; it is the independent second switch in series (v2 §3.3). */
    if (in->q3_settled && in->vh_mv >= STUCK_MIN_VH_MV && (uint32_t)in->out_mv * 100u > (uint32_t)in->vh_mv * OUT_STUCK_PCT) {
        if (++g_stuck_frames >= STUCK_FRAMES) {
            fault_raise(FAULT_E09_FET);
            heater_q3(false);
        }
    } else {
        g_stuck_frames = 0;
    }

    if (fault_blocking() != 0) off = true;
    return off;
}

static uint32_t g_last_frames, g_last_change_ms;
static bool g_hb_init;

void safety_slow(uint32_t now_ms, int32_t mcu_temp_cdeg, uint32_t control_frames, bool control_expected)
{
    /* E07: MCU temperature */
    if (mcu_temp_cdeg > 8500) {
        fault_raise(FAULT_E07_MCUHOT);
        heater_force_off();
    } else if (mcu_temp_cdeg < 7500 && (fault_active_mask() & (1u << FAULT_E07_MCUHOT))) {
        fault_clear(FAULT_E07_MCUHOT);
    }

    /* E08: no control frame for two frames -> the heater is forced off before the watchdog bites */
    if (!g_hb_init || control_frames != g_last_frames) {
        g_hb_init = true;
        g_last_frames = control_frames;
        g_last_change_ms = now_ms;
    } else if (control_expected && (now_ms - g_last_change_ms) > (2u * FRAME_MS + 20u)) {
        heater_force_off();
        fault_raise(FAULT_E08_CONTROL);
    }
}
