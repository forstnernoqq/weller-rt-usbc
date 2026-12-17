#include "pid.h"
#include "fixed.h"

void pid_default_cfg(pid_cfg_t *c)
{
    /* Placeholder gains from §5.5 — to be tuned on the bench. */
    c->kp_q8 = 30 * 256;
    c->ki_q8 = 6 * 256;
    c->kd_q8 = 20 * 256;
    c->kff_q8 = 0;
    c->tau_d_ms = 300;
    c->openloop_band_cdeg = 4000;   /* 40 K */
    c->slew_up_pm = 250;
}

void pid_reset(pid_state_t *s)
{
    s->i_um = 0;
    s->d_filt = 0;
    s->t_prev = 0;
    s->last_out = 0;
    s->init = false;
    s->open_loop = true;
}

static int32_t term(int32_t gain_q8, int32_t cdeg)
{
    /* gain_q8/256 [permille/K] * cdeg/100 [K] */
    return sat_i32(div_round_i64((int64_t)gain_q8 * cdeg, 25600));
}

uint16_t pid_step(const pid_cfg_t *c, pid_state_t *s,
                  int32_t setpoint_cdeg, int32_t temp_cdeg, int32_t cj_cdeg,
                  uint16_t cap_pm, uint32_t dt_ms)
{
    if (dt_ms == 0) dt_ms = 1;
    const int32_t cap = (int32_t)cap_pm;
    const int32_t e = setpoint_cdeg - temp_cdeg;

    if (!s->init) {
        s->t_prev = temp_cdeg;
        s->d_filt = 0;
        s->init = true;
    }

    /* derivative of the measurement, low-pass filtered */
    int32_t d_raw = sat_i32((int64_t)(temp_cdeg - s->t_prev) * 1000 / (int64_t)dt_ms);
    s->t_prev = temp_cdeg;
    s->d_filt += sat_i32((int64_t)(d_raw - s->d_filt) * (int64_t)dt_ms /
                         (int64_t)(c->tau_d_ms + (int32_t)dt_ms));

    int32_t out;
    if (e > c->openloop_band_cdeg) {
        /* heat-up: open loop at the cap, integral cleared */
        s->open_loop = true;
        s->i_um = 0;
        out = cap;
    } else {
        const int32_t p  = term(c->kp_q8, e);
        const int32_t d  = -term(c->kd_q8, s->d_filt);          /* d_filt is in cdeg/s -> K/s via the /100 */
        const int32_t ff = term(c->kff_q8, setpoint_cdeg - cj_cdeg);

        if (s->open_loop) {
            /* bumpless transfer: choose the integral so the output is continuous */
            s->i_um = clamp_i64((int64_t)(s->last_out - p - d - ff) * 1000000LL,
                                -(int64_t)cap * 1000000LL, (int64_t)cap * 1000000LL);
            s->open_loop = false;
        }

        int32_t u = p + d + ff + (int32_t)(s->i_um / 1000000LL);
        /* conditional integration (anti-windup) */
        const bool sat_hi = (u > cap) && (e > 0);
        const bool sat_lo = (u < 0) && (e < 0);
        if (!sat_hi && !sat_lo) {
            s->i_um += (int64_t)c->ki_q8 * e * (int64_t)dt_ms * 10 / 256;
            s->i_um = clamp_i64(s->i_um, -(int64_t)cap * 1000000LL, (int64_t)cap * 1000000LL);
            u = p + d + ff + (int32_t)(s->i_um / 1000000LL);
        }
        out = u;
    }

    out = clamp_i32(out, 0, cap);
    if (out > s->last_out + c->slew_up_pm) out = s->last_out + c->slew_up_pm;
    out = clamp_i32(out, 0, cap);
    s->last_out = out;
    return (uint16_t)out;
}
