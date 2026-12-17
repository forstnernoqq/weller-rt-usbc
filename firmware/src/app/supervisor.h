#ifndef SUPERVISOR_H
#define SUPERVISOR_H
#include <stdint.h>
#include <stdbool.h>
#include "control.h"
#include "power_mgr.h"
#include "cmd.h"

/* Application state machine (§8.2). Pure logic: all external inputs arrive in sup_env_t. */
typedef enum { SUP_BOOT = 0, SUP_PD_WAIT, SUP_OFF, SUP_HEAT, SUP_REG, SUP_STBY, SUP_FAULT, SUP_UPDATE } sup_state_t;

typedef enum { CAL_IDLE = 0, CAL_ZERO_RUN, CAL_ZERO_DONE, CAL_ZERO_FAIL, CAL_POINT_RUN, CAL_POINT_READY,
               CAL_POINT_SAVED, CAL_POINT_FAIL } cal_state_t;

typedef struct {
    uint32_t now_ms;
    meas_t   meas;
    power_status_t pd;
    bool     pd_heat_ok;               /* power_heat_ok() */
    uint32_t display_failed_ms;        /* how long the display has been in DISPLAY_FAILED (0 = fine) */
    bool     auto_heat_allowed;        /* reset cause was power-up or the reset pin */
} sup_env_t;

typedef struct {
    sup_state_t state;
    int16_t  temp_c;                   /* filtered tip temperature, whole C */
    bool     temp_valid;
    int16_t  setpoint_c;               /* active setpoint (standby / boost applied) */
    int16_t  user_setpoint_c;
    uint16_t duty_pm;
    uint16_t duty_cap_pm;
    bool     boost, no_tip, pd_good, pd_degraded, tip_ready, tip_usable, verifying;
    uint8_t  cal_pct;                  /* progress of a running calibration capture */
    uint8_t  pd_v, pd_target_v;
    uint32_t faults_active, faults_latched;
    uint8_t  interlocks;
    cal_state_t cal;
    int16_t  cal_temp_c;               /* measured temperature at capture, for the reference entry */
    int16_t  mcu_temp_c;
    uint8_t  refused;                  /* last command refusal reason (REFUSE_*), cleared on read */
    uint32_t standby_in_s, off_in_s;
    bool     blank_display;            /* auto-off: the UI switches the panel off until the next activity */
    bool     q3_on;                    /* heater supply switch (v2) */
    uint16_t vh_mv;                    /* heater supply voltage */
    uint32_t update_since_ms;          /* SUP_UPDATE: when it was entered (the app resets into the bootloader after a short delay) */
} sup_view_t;

enum { REFUSE_NONE = 0, REFUSE_FAULT, REFUSE_PD, REFUSE_TIP_NOT_READY, REFUSE_SENSOR, REFUSE_DISPLAY, REFUSE_NOT_OFF, REFUSE_NOT_STABLE };

void sup_init(void);
void sup_step(const sup_env_t *env);               /* every 20 ms */
const sup_view_t *sup_view(void);
uint8_t sup_take_refusal(void);
/* Duty cap (permille of the frame). Power limit as in v1; v2 adds the source current: inside the carrier window the average current
 * is carrier_duty * V / R, which must stay below the contract current (v2 §3.1): carrier <= I * R / V. */
uint16_t sup_duty_cap_pm(uint16_t pd_mv, uint16_t src_ma, uint32_t heater_r_mohm, uint16_t power_limit_w, uint16_t duty_cap_user,
                         uint16_t duty_max_pm, uint8_t scale_pct);
/* Q3 may be on: a heating state, the PD interlock and no blocking fault */
bool sup_q3_wanted(sup_state_t st, bool pd_heat_ok, bool fault_blocking);
/* VH interlock: Q3 settled and VH within VH_MIN_PCT .. VH_MAX_PCT of the contract voltage */
bool sup_vh_ok(bool q3_on, uint32_t q3_on_ms, uint16_t vh_mv, uint16_t contract_mv);
/* REFUSE_* reason for an update request in this state (REFUSE_NONE: allowed) */
uint8_t sup_update_refusal(sup_state_t st);
int16_t sup_active_setpoint(sup_state_t st, bool boost);
const char *sup_state_str(sup_state_t s);
uint32_t sup_heartbeat(void);
#endif
