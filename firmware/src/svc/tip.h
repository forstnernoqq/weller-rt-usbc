#ifndef TIP_H
#define TIP_H
#include <stdint.h>
#include <stdbool.h>

/* Tip profile: EMF <-> temperature conversion (§5.3).
 * kind LINEAR  : emf = seebeck * T
 * kind LUT / MEASURED : piecewise-linear through the implicit origin (0 C, 0 nV) and n points. */
#define TIP_MAX_POINTS 8
#define TIP_MEASURED_MAX 4

enum { TIP_KIND_LUT = 0, TIP_KIND_LINEAR = 1, TIP_KIND_MEASURED = 2 };

typedef struct {
    char     name[10];                 /* "WELLER RT" + NUL */
    uint8_t  kind;
    uint16_t seebeck_nv_per_k;          /* kind LINEAR */
    uint16_t t_max_c;                   /* highest allowed setpoint */
    uint16_t heater_r_mohm;             /* 0 = unknown */
    uint8_t  n;                         /* points (LUT / MEASURED) */
    int32_t  t_cdeg[TIP_MAX_POINTS];    /* strictly increasing */
    int32_t  emf_nv[TIP_MAX_POINTS];    /* strictly increasing */
} tip_profile_t;

/* Placeholder sensitivity of the first-run WELLER RT profile. 16 uV/K was a guess; the real tip on this board read 75 C in water at
 * ~100 C (cold junction ~30 C), i.e. about 10 uV/K (measured 2026-11-17, one rough sample). Replace it by measured points (cal point). */
#define TIP_PLACEHOLDER_NV_PER_K 10000

/* First-run default: WELLER RT (preliminary), linear placeholder sensitivity. */
void tip_default_weller_rt(tip_profile_t *t);

int32_t tip_emf_from_temp(const tip_profile_t *t, int32_t t_cdeg);   /* nV */
int32_t tip_temp_from_emf(const tip_profile_t *t, int32_t emf_nv);   /* cdeg */

/* Add a calibration point (temperature, total EMF referred to 0 C). Converts the profile to
 * MEASURED if needed. Replaces a point within 20 K. Returns false if the point would break
 * monotonicity or the table is full. */
bool tip_add_point(tip_profile_t *t, int32_t t_cdeg, int32_t emf_nv);

/* True if the profile came from a measurement (needed for the first-run gate). */
bool tip_is_measured(const tip_profile_t *t);

#endif
