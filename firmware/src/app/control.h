#ifndef CONTROL_H
#define CONTROL_H
#include <stdint.h>
#include <stdbool.h>
#include "../svc/calib.h"
#include "../svc/tip.h"
#include "../lib/pid.h"

/* Per-frame measurement and control (§5.1, §5.5). control_on_burst() runs in the ADC interrupt. */
typedef struct {
    uint32_t seq;              /* odd while the writer is updating (seqlock) */
    uint32_t frame;
    int32_t  temp_cdeg;        /* tip temperature, unfiltered (valid only if .valid) */
    int32_t  temp_disp_cdeg;   /* heavier filtered value for the display */
    int32_t  emf_nv;           /* corrected EMF at the input */
    int32_t  emf_raw_nv;       /* uncalibrated EMF at the input */
    int32_t  cj_cdeg;
    int32_t  mcu_temp_cdeg;    /* board temperature at the jack (cold-junction NTC); v1: MCU die */
    uint16_t vdda_mv;          /* VDD from VREFINT (plausibility only; the conversions use VDD_NOMINAL_MV) */
    uint16_t vh_mv;            /* heater supply after Q3 */
    uint16_t out_mv;           /* heater output node in the measurement hole (must be ~0) */
    uint16_t adc_raw16;
    uint16_t duty_pm;          /* duty applied for the next frame */
    int16_t  setpoint_c;
    uint8_t  valid;
    uint8_t  tc_flags;
} meas_t;

typedef enum { CTRL_OFF = 0, CTRL_REGULATE, CTRL_VERIFY, CTRL_MANUAL } ctrl_mode_t;

void control_init(void);
void meas_read(meas_t *out);                       /* consistent snapshot */
uint32_t control_frames(void);

/* parameters (main loop -> ISR); each call is a short critical section */
void control_set_mode(ctrl_mode_t m);
void control_set_setpoint_cdeg(int32_t sp);
void control_set_duty_cap_pm(uint16_t cap);
void control_set_manual_duty_pm(uint16_t pm);
void control_set_cj_cdeg(int32_t cj);
void control_set_tip(const tip_profile_t *t);
void control_set_cal(const cal_t *c);
void control_set_pid(const pid_cfg_t *c);
void control_set_supply_mv(uint16_t contract_mv);   /* PD contract voltage for the VH checks (0 = none) */
ctrl_mode_t control_mode(void);

/* the VERIFY duty (§5.6) in permille */
#define CTRL_VERIFY_DUTY_PM 150

#endif
