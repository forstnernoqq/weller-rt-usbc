#ifndef PID_H
#define PID_H
#include <stdint.h>
#include <stdbool.h>

/* Positional PID, derivative on the measurement, with feed-forward (§5.5).
 * Units: temperature in 0.01 C ("cdeg"), output in permille of the frame.
 * Gains are fixed point with 8 fractional bits (value x 256):
 *   kp  permille per K          ki  permille per (K*s)
 *   kd  permille*s per K        kff permille per K of (setpoint - cold junction) */
typedef struct {
    int32_t kp_q8;
    int32_t ki_q8;
    int32_t kd_q8;
    int32_t kff_q8;
    int32_t tau_d_ms;           /* derivative filter time constant */
    int32_t openloop_band_cdeg; /* error above which the output is open loop at the cap */
    int32_t slew_up_pm;         /* maximum output increase per step */
} pid_cfg_t;

typedef struct {
    int64_t i_um;               /* integral term in micro-permille */
    int32_t d_filt;             /* filtered dT/dt in cdeg/s */
    int32_t t_prev;
    int32_t last_out;           /* last output in permille */
    bool    init;
    bool    open_loop;
} pid_state_t;

void pid_default_cfg(pid_cfg_t *c);
void pid_reset(pid_state_t *s);
/* Returns the new duty in permille (0..cap_pm). */
uint16_t pid_step(const pid_cfg_t *c, pid_state_t *s,
                  int32_t setpoint_cdeg, int32_t temp_cdeg, int32_t cj_cdeg,
                  uint16_t cap_pm, uint32_t dt_ms);
#endif
