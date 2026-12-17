#ifndef CALIB_H
#define CALIB_H
#include <stdint.h>
#include <stdbool.h>
#include "tip.h"

#define CAL_F_ZERO 0x0001u      /* zero offset valid */
#define CAL_F_GAIN 0x0002u      /* gain correction valid */
#define CAL_GAIN_LIMIT_PPM 50000

typedef struct {
    int32_t  zero_nv;           /* input-referred offset of the measured EMF */
    int32_t  gain_ppm;          /* gain correction, limited to +-50 000 */
    int16_t  cj_offset_cdeg;    /* cold-junction estimate offset (0.01 C) */
    uint16_t flags;
    uint32_t cal_count;
} cal_t;

void cal_default(cal_t *c);

/* EMF (nV) after zero and gain correction: (raw - zero) * (1 + gain) */
int32_t cal_apply(const cal_t *c, int32_t emf_raw_nv);

/* Total EMF referred to 0 C: corrected measurement + cold-junction EMF. */
int32_t cal_total_emf(const cal_t *c, const tip_profile_t *tip, int32_t emf_raw_nv, int32_t cj_cdeg);

/* Zero calibration: the tip is at ambient, so the measured EMF should be zero. The averaged raw EMF
 * becomes the offset. (Any constant cold-junction error is absorbed here, as intended.) */
void cal_set_zero(cal_t *c, int32_t emf_raw_avg_nv);

/* Gain calibration so that the profile gives t_ref at the measured EMF; returns false if the
 * measurement is too small or the result exceeds the limit. */
bool cal_set_gain(cal_t *c, const tip_profile_t *tip, int32_t t_ref_cdeg,
                  int32_t emf_raw_avg_nv, int32_t cj_cdeg);

/* Total EMF (referred to 0 C) for a new calibration point taken at t_ref_cdeg.
 * The measured EMF is relative to the cold junction, so the cold-junction EMF has to be added back. For the lowest point
 * of the profile that EMF depends on the point itself (the first segment runs from the origin to this point), which is
 * solved in closed form: emf_total = emf_corr * T_ref / (T_ref - T_cj). Otherwise the existing profile is used. */
bool cal_point_total_emf(const cal_t *c, const tip_profile_t *tip, int32_t t_ref_cdeg,
                         int32_t emf_raw_avg_nv, int32_t cj_cdeg, int32_t *total_nv);

#endif
