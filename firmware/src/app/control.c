#include "control.h"
#include "safety.h"
#include "power_mgr.h"
#include "../bsp/adc.h"
#include "../bsp/irq.h"
#include "../config.h"
#include "../drv/heater.h"
#include "../drv/tc_sensor.h"
#include "../lib/fixed.h"
#include "../svc/filter.h"
#include <string.h>

static meas_t g_meas;
static volatile uint32_t g_frames;

/* parameters written by the main loop under irq_lock */
static volatile ctrl_mode_t g_mode;
static volatile int32_t g_setpoint_cdeg;
static volatile uint16_t g_duty_cap = 0;
static volatile uint16_t g_manual_pm;
static volatile int32_t g_cj_cdeg = 2500;
static tip_profile_t g_tip;
static cal_t g_cal;
static pid_cfg_t g_pid_cfg;
static volatile uint16_t g_supply_mv;

/* ISR-owned state */
static pid_state_t g_pid;
static iir_t g_f_ctl, g_f_disp;
static int32_t g_mcu_temp = 2500;
static uint16_t g_last_duty;
static ctrl_mode_t g_prev_mode = CTRL_OFF;

void control_init(void)
{
    tip_default_weller_rt(&g_tip);
    cal_default(&g_cal);
    pid_default_cfg(&g_pid_cfg);
    pid_reset(&g_pid);
    iir_reset(&g_f_ctl);
    iir_reset(&g_f_disp);
    memset(&g_meas, 0, sizeof g_meas);
    g_frames = 0;
    g_mode = CTRL_OFF;
    g_duty_cap = 0;
    safety_reset();
}

void meas_read(meas_t *out)
{
    uint32_t s1, s2;
    do {
        s1 = g_meas.seq;
        *out = g_meas;
        s2 = g_meas.seq;
    } while (s1 != s2 || (s1 & 1u));
}

uint32_t control_frames(void) { return g_frames; }
ctrl_mode_t control_mode(void) { return g_mode; }

void control_set_mode(ctrl_mode_t m) { uint32_t p = irq_lock(); g_mode = m; irq_unlock(p); }
void control_set_setpoint_cdeg(int32_t sp) { uint32_t p = irq_lock(); g_setpoint_cdeg = sp; irq_unlock(p); }
void control_set_duty_cap_pm(uint16_t cap) { uint32_t p = irq_lock(); g_duty_cap = cap; irq_unlock(p); }
void control_set_manual_duty_pm(uint16_t pm) { uint32_t p = irq_lock(); g_manual_pm = pm; irq_unlock(p); }
void control_set_cj_cdeg(int32_t cj) { uint32_t p = irq_lock(); g_cj_cdeg = cj; irq_unlock(p); }
void control_set_tip(const tip_profile_t *t) { uint32_t p = irq_lock(); g_tip = *t; irq_unlock(p); }
void control_set_cal(const cal_t *c) { uint32_t p = irq_lock(); g_cal = *c; irq_unlock(p); }
void control_set_pid(const pid_cfg_t *c) { uint32_t p = irq_lock(); g_pid_cfg = *c; irq_unlock(p); }
void control_set_supply_mv(uint16_t mv) { g_supply_mv = mv; }

void control_on_burst(const adc_burst_t *b)
{
    g_frames++;

    /* 1. VDD (the ADC reference) is taken as nominal; VREFINT only tells whether it is plausible */
    const uint16_t vdd_ref = tc_sensor_vdd_mv(b->vref);
    const bool vdda_ok = !VREFINT_CHECK || (vdd_ref >= VDDA_MIN_MV && vdd_ref <= VDDA_MAX_MV);
    const uint16_t vdd = VDD_NOMINAL_MV;
    const uint16_t vdda_report = VREFINT_CHECK ? vdd_ref : VDD_NOMINAL_MV;
    /* 2. raw value on the 16 x 4095 scale, 3. EMF */
    const uint16_t raw = (uint16_t)(filt_trimmed_mean_u16(b->v, ADC_BURST_N, 2) * 16u);
    uint8_t flags = tc_sensor_flags(raw);
    const int32_t emf_raw = tc_sensor_emf_nv(raw, vdd);
    const int32_t ntc = tc_sensor_ntc_cdeg(b->ntc);
    if (ntc == NTC_INVALID) flags |= TCF_CJ_BAD; else g_mcu_temp = ntc;
    const uint16_t vh = tc_sensor_sense_mv(b->vh, vdd), out = tc_sensor_sense_mv(b->out, vdd);

    const int32_t cj = g_cj_cdeg;
    const int32_t emf_cal = cal_apply(&g_cal, emf_raw);
    const int32_t emf_total = sat_i32((int64_t)emf_cal + tip_emf_from_temp(&g_tip, cj));
    const int32_t temp = tip_temp_from_emf(&g_tip, emf_total);
    const bool valid = vdda_ok && !(flags & (TCF_OVERRANGE | TCF_CJ_BAD));

    int32_t temp_f = temp, temp_d = temp;
    if (valid) {
        temp_f = iir_update(&g_f_ctl, temp, 1);
        temp_d = iir_update(&g_f_disp, temp, 3);
    } else {
        iir_reset(&g_f_ctl);
        iir_reset(&g_f_disp);
    }

    /* 4. safety first: it may force the heater off for this frame */
    const bool heating = heater_allowed() && g_mode != CTRL_OFF;      /* intent: survives the forced-off frames */
    const bool q3_settled = heater_q3_on() && heater_q3_on_ms() >= Q3_SETTLE_MS;
    safety_in_t si = {
        .temp_cdeg = temp, .raw16 = raw, .tc_flags = flags, .sample_valid = valid, .vdda_mv = vdda_ok ? VDD_NOMINAL_MV : 0,
        .vh_mv = vh, .out_mv = out, .q3_settled = q3_settled,
        .duty_pm = g_last_duty, .heating = heating, .setpoint_cdeg = g_setpoint_cdeg,
        .tip_tmax_cdeg = (int32_t)g_tip.t_max_c * 100
    };
    bool force_off = safety_fast(&si);
    if (!valid) force_off = true;            /* never regulate blind */
    /* the supply collapsed while the heater was running (the source limits or folds back): heater off, E05 (§5.6, v2 §3.6) */
    const uint16_t supply = g_supply_mv;
    if (q3_settled && supply != 0 && (heating || g_last_duty > 0) && (uint32_t)vh * 100u < (uint32_t)supply * VH_COLLAPSE_PCT) {
        power_vh_lost_isr();
        force_off = true;
    }

    /* 5. duty */
    uint16_t duty = 0;
    const ctrl_mode_t mode = g_mode;
    if (mode != g_prev_mode) { pid_reset(&g_pid); g_prev_mode = mode; }
    if (!force_off && heater_allowed() && mode != CTRL_OFF) {
        const uint16_t cap = g_duty_cap;
        switch (mode) {
        case CTRL_REGULATE:
            duty = pid_step(&g_pid_cfg, &g_pid, g_setpoint_cdeg, temp_f, cj, cap, FRAME_MS);
            break;
        case CTRL_VERIFY:
            duty = cap < CTRL_VERIFY_DUTY_PM ? cap : CTRL_VERIFY_DUTY_PM;
            break;
        case CTRL_MANUAL:
            duty = g_manual_pm < cap ? g_manual_pm : cap;
            break;
        default:
            break;
        }
    } else {
        pid_reset(&g_pid);
    }
    if (force_off) heater_force_off();
    heater_set_duty_pm(duty);
    g_last_duty = heater_last_duty_pm();

    /* 6. publish */
    g_meas.seq++;                            /* odd: update in progress */
    g_meas.frame = g_frames;
    g_meas.temp_cdeg = temp;
    g_meas.temp_disp_cdeg = temp_d;
    g_meas.emf_nv = emf_cal;
    g_meas.emf_raw_nv = emf_raw;
    g_meas.cj_cdeg = cj;
    g_meas.mcu_temp_cdeg = g_mcu_temp;
    g_meas.vdda_mv = vdda_report;
    g_meas.vh_mv = vh;
    g_meas.out_mv = out;
    g_meas.adc_raw16 = raw;
    g_meas.duty_pm = g_last_duty;
    g_meas.setpoint_c = (int16_t)(g_setpoint_cdeg / 100);
    g_meas.valid = valid ? 1u : 0u;
    g_meas.tc_flags = flags;
    g_meas.seq++;                            /* even: consistent */
}

/* The hooks called from the TIM3 interrupt */
void frame_on_meas_point(void);
void frame_on_update(void);
#include "../bsp/tim_frame.h"
void frame_on_meas_point(void)
{
    adc_start_burst();
}
void frame_on_update(void) {}
