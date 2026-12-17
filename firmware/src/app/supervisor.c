#include "supervisor.h"
#include "../config.h"
#include "../drv/heater.h"
#include "../svc/calib.h"
#include "../svc/fault.h"
#include "../svc/log.h"
#include "../svc/settings.h"
#include "../lib/fixed.h"

#define BOOT_HOLD_MS        1000u
#define BAND_IN_CDEG         500      /* +-5 K */
#define BAND_OUT_CDEG       1500      /* 15 K */
#define BAND_IN_HOLD_MS     2000u
#define BAND_OUT_HOLD_MS     500u
#define VERIFY_PASS_MS      1000u
#define VERIFY_FAIL_MS      1500u
#define VERIFY_RISE_CDEG     200
#define FAULT_MIN_DWELL_MS  2000u
#define FRESH_MAX_MS         180u
#define CAL_FRAMES            60
#define CAL_TIMEOUT_MS     10000u
#define DISPLAY_DEAD_MS    10000u

static sup_state_t g_state;
static sup_view_t g_view;
static uint32_t g_hb;
static uint32_t g_state_since, g_last_activity, g_boost_until, g_band_since, g_verify_t0, g_boot_ms;
static uint32_t g_last_frame, g_last_frame_ms;
static int32_t g_verify_temp0;
static bool g_solder_cal;                   /* see sup_active_setpoint */
static uint32_t g_solder_cal_until;
static bool g_boost, g_verify_failed, g_verifying, g_first_pass, g_in_band, g_out_band, g_blank, g_started;
static uint8_t g_cap_scale = 100;
static bool g_manual;
static uint16_t g_manual_pm;
static uint32_t g_manual_until;
static uint8_t g_refused;
static bool g_fresh;
static uint32_t g_update_since;

/* calibration capture */
static cal_state_t g_cal;
static int64_t g_cal_sum_emf, g_cal_sum_temp, g_cal_sum_cj;
static int g_cal_n;
static uint32_t g_cal_t0, g_cal_last_frame;
static int32_t g_cal_emf_avg, g_cal_cj_avg;
static int16_t g_cal_temp_c;

const char *sup_state_str(sup_state_t s)
{
    static const char *const N[] = { "BOOT", "PD_WAIT", "OFF", "HEAT", "REG", "STBY", "FAULT", "UPDATE" };
    return N[(unsigned)s <= SUP_UPDATE ? s : 0];
}

uint32_t sup_heartbeat(void) { return g_hb; }
const sup_view_t *sup_view(void) { return &g_view; }
uint8_t sup_take_refusal(void) { uint8_t r = g_refused; g_refused = 0; return r; }

void sup_init(void)
{
    g_state = SUP_BOOT;
    g_view = (sup_view_t){ 0 };
    g_state_since = 0;
    g_boost = g_verify_failed = g_verifying = g_blank = g_started = g_solder_cal = false;
    g_cap_scale = 100;
    g_manual = false;
    g_cal = CAL_IDLE;
    g_hb = 0;
    g_refused = 0;
    g_first_pass = true;
    g_last_frame = 0;
    g_update_since = 0;
    control_set_mode(CTRL_OFF);
    cmd_init();
}

uint16_t sup_duty_cap_pm(uint16_t pd_mv, uint16_t src_ma, uint32_t heater_r_mohm, uint16_t power_limit_w, uint16_t duty_cap_user,
                         uint16_t duty_max_pm, uint8_t scale_pct)
{
    uint32_t cap = duty_cap_user;
    if (heater_r_mohm > 0 && power_limit_w > 0 && pd_mv >= 5000) {
        const uint64_t v_mv = pd_mv;
        uint64_t c = (uint64_t)power_limit_w * 1000000u * heater_r_mohm / (v_mv * v_mv);   /* permille of V^2/R */
        cap = c > 1000u ? 1000u : (uint32_t)c;
    }
    if (cap > duty_max_pm) cap = duty_max_pm;
    if (heater_r_mohm > 0 && src_ma > 0 && pd_mv >= 5000) {
        /* carrier duty <= I * R / V (permille: mA * mOhm / mV), as an average over the frame: x window / frame */
        uint64_t carrier = (uint64_t)src_ma * heater_r_mohm / pd_mv;
        if (carrier > 1000u) carrier = 1000u;
        const uint32_t c = (uint32_t)(carrier * duty_max_pm / 1000u);
        if (c < cap) cap = c;
    }
    cap = cap * scale_pct / 100u;
    return (uint16_t)cap;
}

bool sup_q3_wanted(sup_state_t st, bool pd_heat_ok, bool fault_blocking)
{
    return (st == SUP_HEAT || st == SUP_REG || st == SUP_STBY) && pd_heat_ok && !fault_blocking;
}

bool sup_vh_ok(bool q3_on, uint32_t q3_on_ms, uint16_t vh_mv, uint16_t contract_mv)
{
    if (!q3_on || q3_on_ms < Q3_SETTLE_MS || contract_mv == 0) return false;
    const uint32_t v = (uint32_t)vh_mv * 100u;
    return v >= (uint32_t)contract_mv * VH_MIN_PCT && v <= (uint32_t)contract_mv * VH_MAX_PCT;
}

uint8_t sup_update_refusal(sup_state_t st)
{
    return (st == SUP_HEAT || st == SUP_REG || st == SUP_STBY) ? REFUSE_NOT_OFF : REFUSE_NONE;
}

static int32_t user_setpoint_limit_c(void)
{
    const settings_t *s = settings_get();
    const tip_profile_t *tip = tip_get();
    return min_i32(s->max_temp_c, tip->t_max_c);
}

#define UNCAL_MAX_C 200      /* indicated limit until the tip is fully calibrated */
#define SOLDER_CAL_MAX_C 300 /* ... raised to this while a solder-reference calibration is on screen (the melting point must be reachable) */
#define SOLDER_CAL_MODE_MS 600000u   /* the mode expires unless the UI asserts it again (button activity does) */

int16_t sup_active_setpoint(sup_state_t st, bool boost)
{
    const settings_t *s = settings_get();
    int32_t lim = user_setpoint_limit_c();
#if !HEATER_DUMMY_LOAD
    if (!settings_tip_ready()) lim = min_i32(lim, g_solder_cal ? SOLDER_CAL_MAX_C : UNCAL_MAX_C);
#endif
    int32_t sp = clamp_i32(s->setpoint_c, min_i32(SETPOINT_MIN_C, lim), lim);
    if (st == SUP_STBY) sp = min_i32(s->standby_temp_c, sp);
    else if (boost && s->boost_delta_c > 0) sp = min_i32(sp + s->boost_delta_c, lim);
    return (int16_t)sp;
}

static void enter(sup_state_t st, uint32_t now)
{
    if (st != SUP_HEAT) g_manual = false;
    if (g_state != st) LOGI("sup", "%s -> %s", sup_state_str(g_state), sup_state_str(st));
    g_state = st;
    g_state_since = now;
    g_in_band = g_out_band = false;
}

static void refuse(uint8_t why) { g_refused = why; }

/* Faults that take the supervisor into the FAULT state. A non-latched E05 (power lost) only drops the heater
 * interlock and sends us back to PD_WAIT while the power is renegotiated; it becomes a fault screen once latched. */
static bool fault_state_needed(void)
{
    uint32_t m = fault_blocking();
    if (!(fault_latched_mask() & (1u << FAULT_E05_POWER))) m &= ~(1u << FAULT_E05_POWER);
    return m != 0;
}

static bool display_ok(const sup_env_t *e)
{
    if (!DISPLAY_REQUIRED) return true;
    return e->display_failed_ms == 0 || (e->now_ms - e->display_failed_ms) <= DISPLAY_DEAD_MS;
}

static bool vdda_ok(const sup_env_t *e) { return e->meas.vdda_mv >= VDDA_MIN_MV && e->meas.vdda_mv <= VDDA_MAX_MV; }

static bool tip_gate_ok(void)
{
#if HEATER_DUMMY_LOAD
    return true;
#else
    return settings_tip_usable();
#endif
}

static void cal_reset_acc(void) { g_cal_sum_emf = g_cal_sum_temp = g_cal_sum_cj = 0; g_cal_n = 0; g_cal_last_frame = 0; }

static void apply_tip_cal(void)
{
    control_set_tip(tip_get());
    control_set_cal(cal_get());
}

static void handle_cmd(const cmd_t *c, const sup_env_t *e)
{
    const uint32_t now = e->now_ms;
    const settings_t *s = settings_get();
    switch ((cmd_type_t)c->type) {
    case CMD_ACTIVITY:
        g_last_activity = now;
        g_blank = false;
        if (g_state == SUP_STBY) { enter(SUP_HEAT, now); }
        break;

    case CMD_SET_SETPOINT: {
        settings_t n = *s;
        n.setpoint_c = (int16_t)clamp_i32(c->arg, SETPOINT_MIN_C, user_setpoint_limit_c());
        settings_update(&n, now);
        g_last_activity = now;
        break;
    }

    case CMD_HEATER_TOGGLE:
        g_last_activity = now;
        g_blank = false;
        if (g_state == SUP_HEAT || g_state == SUP_REG || g_state == SUP_STBY) {
            enter(SUP_OFF, now);
            g_verifying = false;
        } else if (g_state == SUP_OFF) {
            g_verify_failed = false;
            if (fault_any_blocking()) refuse(REFUSE_FAULT);
            else if (!e->pd_heat_ok) refuse(REFUSE_PD);
            else if (!tip_gate_ok()) refuse(REFUSE_TIP_NOT_READY);
            else if (!g_fresh || !e->meas.valid || !vdda_ok(e)) refuse(REFUSE_SENSOR);
            else if (!display_ok(e)) refuse(REFUSE_DISPLAY);
            else if (g_cal != CAL_IDLE && g_cal != CAL_ZERO_DONE && g_cal != CAL_POINT_SAVED) refuse(REFUSE_NOT_OFF);
            else {
                enter(SUP_HEAT, now);
                g_boost = false;
#if HEATER_DUMMY_LOAD
                g_verifying = false;
#else
                g_verifying = true;
                g_verify_t0 = now;
                g_verify_temp0 = e->meas.temp_cdeg;
#endif
            }
        } else if (g_state == SUP_FAULT) {
            refuse(REFUSE_FAULT);
        }
        break;

    case CMD_BOOST_TOGGLE:
        g_last_activity = now;
        if ((g_state == SUP_HEAT || g_state == SUP_REG) && s->boost_delta_c > 0) {
            g_boost = !g_boost;
            g_boost_until = now + (uint32_t)s->boost_s * 1000u;
        }
        break;

    case CMD_STANDBY_TOGGLE:
        g_last_activity = now;
        if (g_state == SUP_HEAT || g_state == SUP_REG) enter(SUP_STBY, now);
        else if (g_state == SUP_STBY) enter(SUP_HEAT, now);
        break;

    case CMD_ACK_FAULT:
        fault_ack_all();
        g_last_activity = now;
        break;

    case CMD_CAL_ZERO:
        if (g_state != SUP_OFF) { refuse(REFUSE_NOT_OFF); break; }
        g_cal = CAL_ZERO_RUN; g_cal_t0 = now; cal_reset_acc();
        break;

    case CMD_CAL_POINT_CAPTURE:
        if (g_state != SUP_REG) { refuse(REFUSE_NOT_STABLE); break; }
        g_cal = CAL_POINT_RUN; g_cal_t0 = now; cal_reset_acc();
        break;

    case CMD_CAL_POINT_COMMIT:
        if (g_cal == CAL_POINT_READY) {
            tip_profile_t t = *tip_get();
            int32_t total;
            if (cal_point_total_emf(cal_get(), &t, c->arg * 100, g_cal_emf_avg, g_cal_cj_avg, &total) &&
                tip_add_point(&t, c->arg * 100, total)) {
                t.t_max_c = (uint16_t)min_i32(t.t_max_c, 450);
                tip_store_measured(&t);
                apply_tip_cal();
                g_cal = CAL_POINT_SAVED;
            } else {
                g_cal = CAL_POINT_FAIL;
            }
        }
        break;

    case CMD_CAL_CANCEL:
        g_cal = CAL_IDLE;
        break;

    case CMD_CAL_RESET: {
        cal_t k; cal_default(&k); cal_store(&k);
        settings_t n = *s; n.tip_index = TIP_INDEX_NONE; settings_update(&n, now);
        apply_tip_cal();
        g_cal = CAL_IDLE;
        break;
    }

    case CMD_TIP_SELECT: {
        settings_t n = *s;
        n.tip_index = (uint8_t)c->arg;
        settings_update(&n, now);
        apply_tip_cal();
        break;
    }

    case CMD_PD_RETRY:
        power_retry(now);
        break;

    case CMD_MANUAL_DUTY: {
        /* open-loop bench test (console): from OFF, at most 10 % for at most 10 s, same interlocks */
        const uint32_t pm = (uint32_t)c->arg & 0xFFFFu, secs = ((uint32_t)c->arg >> 16) & 0xFFu;
        if (pm == 0) { if (g_manual && g_state == SUP_HEAT) { g_manual = false; enter(SUP_OFF, now); } break; }
        if (g_state != SUP_OFF) { refuse(REFUSE_NOT_OFF); break; }
        if (fault_any_blocking()) { refuse(REFUSE_FAULT); break; }
        if (!e->pd_heat_ok) { refuse(REFUSE_PD); break; }
        if (!g_fresh || !e->meas.valid || !vdda_ok(e)) { refuse(REFUSE_SENSOR); break; }
        g_manual = true;
        g_manual_pm = (uint16_t)(pm > 100u ? 100u : pm);
        g_manual_until = now + (secs == 0 || secs > 10u ? 5u : secs) * 1000u;
        g_verifying = false;
        enter(SUP_HEAT, now);
        break;
    }

    case CMD_CAL_SOLDER_MODE:
        g_solder_cal = (c->arg != 0) && settings_tip_usable();      /* needs the zero calibration */
        g_solder_cal_until = now + SOLDER_CAL_MODE_MS;
        break;

    case CMD_CAL_CJ_OFFSET: {
        cal_t k = *cal_get();
        k.cj_offset_cdeg = (int16_t)clamp_i32(c->arg, -1500, 1500);
        cal_store(&k);
        apply_tip_cal();
        break;
    }

    case CMD_ENTER_UPDATE: {
        const uint8_t r = sup_update_refusal(g_state);
        if (r != REFUSE_NONE) { refuse(r); break; }
        control_set_mode(CTRL_OFF);
        heater_q3(false);                      /* also forces the PWM off */
        g_verifying = false;
        g_cal = CAL_IDLE;
        g_update_since = now ? now : 1u;
        enter(SUP_UPDATE, now);
        LOGW("sup", "USB update mode: resetting into the bootloader");
        break;
    }

    case CMD_FACTORY_RESET:
        settings_factory_reset(now);
        apply_tip_cal();
        g_cal = CAL_IDLE;
        enter(SUP_OFF, now);
        break;

    default:
        break;
    }
}

static void cal_service(const sup_env_t *e)
{
    const uint32_t now = e->now_ms;
    const bool new_frame = e->meas.frame != g_cal_last_frame;
    if (g_cal == CAL_ZERO_RUN) {
        if (g_state != SUP_OFF || (now - g_cal_t0) > CAL_TIMEOUT_MS) { g_cal = CAL_ZERO_FAIL; return; }
        if (new_frame && e->meas.valid) {
            g_cal_last_frame = e->meas.frame;
            g_cal_sum_emf += e->meas.emf_raw_nv;
            if (++g_cal_n >= CAL_FRAMES) {
                cal_t k = *cal_get();
                cal_set_zero(&k, (int32_t)(g_cal_sum_emf / g_cal_n));
                cal_store(&k);
                apply_tip_cal();
                g_cal = CAL_ZERO_DONE;
            }
        }
    } else if (g_cal == CAL_POINT_RUN) {
        if (g_state != SUP_REG || (now - g_cal_t0) > CAL_TIMEOUT_MS) { g_cal = CAL_POINT_FAIL; return; }
        if (new_frame && e->meas.valid) {
            g_cal_last_frame = e->meas.frame;
            g_cal_sum_emf += e->meas.emf_raw_nv;
            g_cal_sum_temp += e->meas.temp_cdeg;
            g_cal_sum_cj += e->meas.cj_cdeg;
            if (++g_cal_n >= CAL_FRAMES) {
                g_cal_emf_avg = (int32_t)(g_cal_sum_emf / g_cal_n);          /* raw (uncalibrated) EMF */
                g_cal_cj_avg = (int32_t)(g_cal_sum_cj / g_cal_n);
                g_cal_temp_c = (int16_t)(div_round_i64(g_cal_sum_temp / g_cal_n, 100));
                g_cal = CAL_POINT_READY;
            }
        }
    }
}

void sup_step(const sup_env_t *e)
{
    const uint32_t now = e->now_ms;
    g_hb++;
    if (!g_started) { g_started = true; g_boot_ms = now; g_last_activity = now; g_state_since = now; }
    const settings_t *s = settings_get();
    if (g_solder_cal && time_reached(now, g_solder_cal_until)) g_solder_cal = false;
    if (g_state == SUP_FAULT || g_state == SUP_BOOT || g_state == SUP_PD_WAIT) g_solder_cal = false;

    /* freshness of the measurement (the control interrupt is alive) */
    if (e->meas.frame != g_last_frame) { g_last_frame = e->meas.frame; g_last_frame_ms = now; }
    g_fresh = e->meas.frame > 0 && (now - g_last_frame_ms) <= FRESH_MAX_MS;

    power_set_target(s->pd_target_v);

    /* user / console commands */
    cmd_t c;
    while (cmd_pop(&c)) handle_cmd(&c, e);

    /* faults pre-empt everything */
    if (g_state != SUP_FAULT && g_state != SUP_BOOT && g_state != SUP_UPDATE && fault_state_needed()) {
        control_set_mode(CTRL_OFF);
        heater_force_off();
        g_verifying = false;
        enter(SUP_FAULT, now);
    }

    /* adaptive back-off after a collapse at the lowest level (§6.6) */
    if (power_take_collapse_at_lowest() && g_cap_scale > 25) g_cap_scale = (uint8_t)(g_cap_scale - 25);

    /* boost timeout */
    if (g_boost && time_reached(now, g_boost_until)) g_boost = false;

    switch (g_state) {
    case SUP_BOOT:
        if ((now - g_boot_ms) >= BOOT_HOLD_MS) {
            power_start(now);
            enter(SUP_PD_WAIT, now);
        }
        break;

    case SUP_PD_WAIT: {
        const pm_state_t ps = e->pd.state;
        if (ps == PM_GOOD || ps == PM_LOW_5V) {
            enter(SUP_OFF, now);
            if (g_first_pass) {
                g_first_pass = false;
                if ((s->flags & SET_FLAG_AUTO_HEAT) && e->auto_heat_allowed && tip_gate_ok()) cmd_push(CMD_HEATER_TOGGLE, 0);
            }
        }
        break;
    }

    case SUP_OFF:
        g_view.no_tip = false;
        break;

    case SUP_HEAT:
    case SUP_REG:
    case SUP_STBY: {
        if (e->pd.state != PM_GOOD) { control_set_mode(CTRL_OFF); heater_force_off(); enter(SUP_PD_WAIT, now); break; }

        if (g_manual) {                                   /* console bench test: nothing else applies */
            if (time_reached(now, g_manual_until)) { g_manual = false; enter(SUP_OFF, now); }
            break;
        }

        /* tip verification pulse (§5.6): 15 % for up to 1.5 s must raise the temperature by 2 K */
        if (g_verifying) {
            const uint32_t el = now - g_verify_t0;
            if (el >= VERIFY_PASS_MS && e->meas.valid && (e->meas.temp_cdeg - g_verify_temp0) >= VERIFY_RISE_CDEG) {
                g_verifying = false;
                LOGI("sup", "tip verified: +%d.%02d K", (int)((e->meas.temp_cdeg - g_verify_temp0) / 100),
                     (int)((e->meas.temp_cdeg - g_verify_temp0) % 100));
            } else if (el >= VERIFY_FAIL_MS) {
                g_verifying = false;
                g_verify_failed = true;
                control_set_mode(CTRL_OFF);
                heater_force_off();
                LOGW("sup", "tip verification failed: NO TIP");
                enter(SUP_OFF, now);
                break;
            }
        }

        /* idle timers */
        if ((g_state == SUP_HEAT || g_state == SUP_REG) && s->standby_min > 0 &&
            (now - g_last_activity) >= (uint32_t)s->standby_min * 60000u) {
            enter(SUP_STBY, now);
        }
        if (g_state == SUP_STBY && s->auto_off_min > 0 &&
            (now - g_state_since) >= (uint32_t)s->auto_off_min * 60000u) {
            g_blank = true;
            enter(SUP_OFF, now);
            break;
        }

        /* READY band */
        if (g_state != SUP_STBY) {
            const int32_t err = (int32_t)sup_active_setpoint(g_state, g_boost) * 100 - e->meas.temp_disp_cdeg;
            if (g_state == SUP_HEAT && !g_verifying) {
                if (abs_i32(err) <= BAND_IN_CDEG && e->meas.valid) {
                    if (!g_in_band) { g_in_band = true; g_band_since = now; }
                    else if ((now - g_band_since) >= BAND_IN_HOLD_MS) { enter(SUP_REG, now); }
                } else g_in_band = false;
            } else if (g_state == SUP_REG) {
                if (abs_i32(err) > BAND_OUT_CDEG) {
                    if (!g_out_band) { g_out_band = true; g_band_since = now; }
                    else if ((now - g_band_since) >= BAND_OUT_HOLD_MS) { enter(SUP_HEAT, now); }
                } else g_out_band = false;
            }
        }
        break;
    }

    case SUP_UPDATE:                                      /* terminal: the app resets into the ROM bootloader */
        control_set_mode(CTRL_OFF);
        heater_force_off();
        break;

    case SUP_FAULT:
        control_set_mode(CTRL_OFF);
        if (!fault_state_needed() && (now - g_state_since) >= FAULT_MIN_DWELL_MS) enter(SUP_OFF, now);
        break;
    }

    cal_service(e);

    /* ---- outputs to the control interrupt and the heater driver ---------------------------------- */
    const bool heating_state = (g_state == SUP_HEAT || g_state == SUP_REG || g_state == SUP_STBY);
    uint8_t il = 0;
    if (heating_state) il |= IL_STATE;
    if (e->pd_heat_ok) il |= IL_PD;
    if (!fault_any_blocking()) il |= IL_NOFAULT;
    if (vdda_ok(e)) il |= IL_VDDA;
    if (g_fresh) il |= IL_FRESH;
    if (display_ok(e)) il |= IL_DISPLAY;
    /* Q3 (v2 §3.3): on only while heating is wanted and possible; it opens slowly, so the PWM is gated by IL_VH as well */
    const bool q3 = sup_q3_wanted(g_state, e->pd_heat_ok, fault_any_blocking());
    if (q3 != heater_q3_on()) heater_q3(q3);
    if (sup_vh_ok(heater_q3_on(), heater_q3_on_ms(), e->meas.vh_mv, e->pd.contract_mv)) il |= IL_VH;
    heater_set_interlocks(il);
    control_set_supply_mv(heater_q3_on() ? e->pd.contract_mv : 0);

    const tip_profile_t *tip = tip_get();
    const int16_t sp = sup_active_setpoint(g_state, g_boost);
    control_set_setpoint_cdeg((int32_t)sp * 100);
    const uint32_t r_mohm = tip->heater_r_mohm ? tip->heater_r_mohm : s->heater_r_mohm;
    uint16_t src_ma = e->pd.contract_ma;
    if (s->source_max_ma && (src_ma == 0 || s->source_max_ma < src_ma)) src_ma = s->source_max_ma;
    const uint16_t cap = sup_duty_cap_pm(e->pd.contract_mv, src_ma, r_mohm, s->power_limit_w, s->duty_cap_pm,
                                         heater_timing()->duty_max_pm, g_cap_scale);
    control_set_duty_cap_pm(cap);
    if (!heating_state) control_set_mode(CTRL_OFF);
    else if (g_manual) { control_set_manual_duty_pm(g_manual_pm); control_set_mode(CTRL_MANUAL); }
    else control_set_mode(g_verifying ? CTRL_VERIFY : CTRL_REGULATE);

    /* ---- view for the UI -------------------------------------------------------------------------- */
    sup_view_t *v = &g_view;
    v->state = g_state;
    v->temp_valid = e->meas.valid != 0;
    v->temp_c = (int16_t)div_round_i64(e->meas.temp_disp_cdeg, 100);
    v->setpoint_c = sp;
    v->user_setpoint_c = (int16_t)clamp_i32(s->setpoint_c, SETPOINT_MIN_C, user_setpoint_limit_c());
    v->duty_pm = e->meas.duty_pm;
    v->duty_cap_pm = cap;
    v->boost = g_boost;
    v->no_tip = g_verify_failed || (g_state == SUP_OFF && g_fresh && !e->meas.valid);
    v->pd_good = e->pd.pg_good;
    v->pd_degraded = e->pd.degraded;
    v->pd_v = e->pd.level_v;
    v->pd_target_v = s->pd_target_v;
    v->tip_ready = settings_tip_ready();
    v->tip_usable = tip_gate_ok();
    v->cal_pct = (uint8_t)((g_cal == CAL_ZERO_RUN || g_cal == CAL_POINT_RUN) ? (g_cal_n * 100 / CAL_FRAMES) : 0);
    v->verifying = g_verifying;
    v->faults_active = fault_active_mask();
    v->faults_latched = fault_latched_mask();
    v->interlocks = il;
    v->cal = g_cal;
    v->cal_temp_c = g_cal_temp_c;
    v->mcu_temp_c = (int16_t)div_round_i64(e->meas.mcu_temp_cdeg, 100);
    v->refused = g_refused;
    v->standby_in_s = (s->standby_min && (g_state == SUP_HEAT || g_state == SUP_REG))
                      ? (uint32_t)(((uint32_t)s->standby_min * 60000u > now - g_last_activity)
                                   ? ((uint32_t)s->standby_min * 60000u - (now - g_last_activity)) / 1000u : 0) : 0;
    v->off_in_s = (s->auto_off_min && g_state == SUP_STBY)
                  ? (uint32_t)(((uint32_t)s->auto_off_min * 60000u > now - g_state_since)
                               ? ((uint32_t)s->auto_off_min * 60000u - (now - g_state_since)) / 1000u : 0) : 0;
    v->blank_display = g_blank;
    v->q3_on = heater_q3_on();
    v->vh_mv = e->meas.vh_mv;
    v->update_since_ms = g_state == SUP_UPDATE ? g_update_since : 0;
}
