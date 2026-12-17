#include "tip.h"
#include "../lib/fixed.h"
#include <string.h>

void tip_default_weller_rt(tip_profile_t *t)
{
    memset(t, 0, sizeof *t);
    strcpy(t->name, "WELLER RT");
    t->kind = TIP_KIND_LINEAR;
    t->seebeck_nv_per_k = TIP_PLACEHOLDER_NV_PER_K;      /* placeholder, see §5.3 */
    t->t_max_c = 450;
    t->heater_r_mohm = 0;
}

bool tip_is_measured(const tip_profile_t *t)
{
    return t->kind == TIP_KIND_MEASURED && t->n >= 1;
}

/* point i of the table including the implicit origin at index 0 */
static void pt(const tip_profile_t *t, int i, int32_t *x_t, int32_t *x_e)
{
    if (i == 0) { *x_t = 0; *x_e = 0; }
    else { *x_t = t->t_cdeg[i - 1]; *x_e = t->emf_nv[i - 1]; }
}

int32_t tip_emf_from_temp(const tip_profile_t *t, int32_t t_cdeg)
{
    if (t->kind == TIP_KIND_LINEAR || t->n == 0)
        return sat_i32(div_round_i64((int64_t)t_cdeg * (t->kind == TIP_KIND_LINEAR ? t->seebeck_nv_per_k : TIP_PLACEHOLDER_NV_PER_K), 100));
    int seg = 1;                              /* segment [seg-1, seg] */
    while (seg < t->n && t_cdeg > t->t_cdeg[seg - 1]) seg++;
    int32_t t0, e0, t1, e1;
    if (seg > t->n) seg = t->n;               /* extrapolate with the last slope */
    pt(t, seg - 1, &t0, &e0);
    pt(t, seg, &t1, &e1);
    if (t1 == t0) return e0;
    return sat_i32((int64_t)e0 + div_round_i64((int64_t)(t_cdeg - t0) * (e1 - e0), t1 - t0));
}

int32_t tip_temp_from_emf(const tip_profile_t *t, int32_t emf_nv)
{
    if (t->kind == TIP_KIND_LINEAR || t->n == 0) {
        int32_t s = (t->kind == TIP_KIND_LINEAR) ? (int32_t)t->seebeck_nv_per_k : TIP_PLACEHOLDER_NV_PER_K;
        if (s <= 0) s = 1;
        return sat_i32(div_round_i64((int64_t)emf_nv * 100, s));
    }
    int seg = 1;
    while (seg < t->n && emf_nv > t->emf_nv[seg - 1]) seg++;
    if (seg > t->n) seg = t->n;
    int32_t t0, e0, t1, e1;
    pt(t, seg - 1, &t0, &e0);
    pt(t, seg, &t1, &e1);
    if (e1 == e0) return t0;
    return sat_i32((int64_t)t0 + div_round_i64((int64_t)(emf_nv - e0) * (t1 - t0), e1 - e0));
}

bool tip_add_point(tip_profile_t *t, int32_t t_cdeg, int32_t emf_nv)
{
    if (t_cdeg <= 0 || emf_nv <= 0) return false;
    if (t->kind != TIP_KIND_MEASURED) {
        t->kind = TIP_KIND_MEASURED;
        t->n = 0;
        memset(t->t_cdeg, 0, sizeof t->t_cdeg);
        memset(t->emf_nv, 0, sizeof t->emf_nv);
        strcpy(t->name, "MEASURED");
    }
    /* replace an existing point within 20 K */
    for (uint8_t i = 0; i < t->n; i++) {
        if (abs_i32(t->t_cdeg[i] - t_cdeg) < 2000) {
            int32_t save_t = t->t_cdeg[i], save_e = t->emf_nv[i];
            t->t_cdeg[i] = t_cdeg; t->emf_nv[i] = emf_nv;
            /* verify monotonicity after the replacement */
            bool ok = true;
            for (uint8_t k = 0; k < t->n; k++) {
                int32_t pt_ = (k == 0) ? 0 : t->t_cdeg[k - 1];
                int32_t pe_ = (k == 0) ? 0 : t->emf_nv[k - 1];
                if (t->t_cdeg[k] <= pt_ || t->emf_nv[k] <= pe_) ok = false;
            }
            if (!ok) { t->t_cdeg[i] = save_t; t->emf_nv[i] = save_e; return false; }
            return true;
        }
    }
    if (t->n >= TIP_MEASURED_MAX) return false;
    /* insert sorted by temperature */
    uint8_t pos = 0;
    while (pos < t->n && t->t_cdeg[pos] < t_cdeg) pos++;
    /* monotonic EMF with neighbours */
    int32_t lo_e = (pos == 0) ? 0 : t->emf_nv[pos - 1];
    if (emf_nv <= lo_e) return false;
    if (pos < t->n && emf_nv >= t->emf_nv[pos]) return false;
    for (uint8_t i = t->n; i > pos; i--) {
        t->t_cdeg[i] = t->t_cdeg[i - 1];
        t->emf_nv[i] = t->emf_nv[i - 1];
    }
    t->t_cdeg[pos] = t_cdeg;
    t->emf_nv[pos] = emf_nv;
    t->n++;
    return true;
}
