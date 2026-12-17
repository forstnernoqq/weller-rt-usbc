#include "calib.h"
#include "../lib/fixed.h"
#include <string.h>

void cal_default(cal_t *c)
{
    memset(c, 0, sizeof *c);
}

int32_t cal_apply(const cal_t *c, int32_t emf_raw_nv)
{
    int64_t v = (int64_t)emf_raw_nv - c->zero_nv;
    v = div_round_i64(v * (1000000LL + c->gain_ppm), 1000000LL);
    return sat_i32(v);
}

int32_t cal_total_emf(const cal_t *c, const tip_profile_t *tip, int32_t emf_raw_nv, int32_t cj_cdeg)
{
    return sat_i32((int64_t)cal_apply(c, emf_raw_nv) + tip_emf_from_temp(tip, cj_cdeg));
}

void cal_set_zero(cal_t *c, int32_t emf_raw_avg_nv)
{
    c->zero_nv = emf_raw_avg_nv;
    c->flags |= CAL_F_ZERO;
    c->cal_count++;
}

bool cal_set_gain(cal_t *c, const tip_profile_t *tip, int32_t t_ref_cdeg,
                  int32_t emf_raw_avg_nv, int32_t cj_cdeg)
{
    const int64_t meas = (int64_t)emf_raw_avg_nv - c->zero_nv;     /* without gain */
    if (meas < 100000) return false;                                /* < 100 uV: too small */
    const int64_t want = (int64_t)tip_emf_from_temp(tip, t_ref_cdeg) - tip_emf_from_temp(tip, cj_cdeg);
    if (want <= 0) return false;
    int64_t g = div_round_i64(want * 1000000LL, meas) - 1000000LL;
    if (g > CAL_GAIN_LIMIT_PPM || g < -CAL_GAIN_LIMIT_PPM) return false;
    c->gain_ppm = (int32_t)g;
    c->flags |= CAL_F_GAIN;
    c->cal_count++;
    return true;
}

bool cal_point_total_emf(const cal_t *c, const tip_profile_t *tip, int32_t t_ref_cdeg,
                         int32_t emf_raw_avg_nv, int32_t cj_cdeg, int32_t *total_nv)
{
    const int32_t emf = cal_apply(c, emf_raw_avg_nv);
    if (emf <= 0) return false;
    const bool has_lower = tip_is_measured(tip) && tip->n > 0 && tip->t_cdeg[0] < t_ref_cdeg - 2000;
    if (!has_lower) {
        /* the new point becomes the first one: solve emf_total = emf + emf_total * T_cj / T_ref */
        if (t_ref_cdeg <= cj_cdeg + 1000) return false;
        *total_nv = sat_i32(div_round_i64((int64_t)emf * t_ref_cdeg, t_ref_cdeg - cj_cdeg));
    } else {
        *total_nv = sat_i32((int64_t)emf + tip_emf_from_temp(tip, cj_cdeg));
    }
    return true;
}
