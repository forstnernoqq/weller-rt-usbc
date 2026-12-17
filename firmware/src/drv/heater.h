#ifndef HEATER_H
#define HEATER_H
#include <stdint.h>
#include <stdbool.h>
#include "../config.h"

/* Heater driver (§2.4, §5.4, §5.6, v2 §3). The ONLY module that hands PB9 to the timer and that switches Q3.
 * The heater runs only while every interlock holds; any failure forces PB9 low. */

/* runtime interlocks (§5.6); the 8th interlock, HEATER_ENABLED, is a build switch */
#define IL_STATE     0x01u   /* supervisor state is HEAT, REG or STBY */
#define IL_PD        0x02u   /* PD contract >= 9 V for >= 300 ms, no change in the last 200 ms */
#define IL_NOFAULT   0x04u   /* no latched or active blocking fault */
#define IL_VDDA      0x08u   /* VDD within 3.0 .. 3.6 V */
#define IL_FRESH     0x10u   /* a fresh valid temperature sample (<= 2 frames old) */
#define IL_DISPLAY   0x20u   /* display OK, or not required */
#define IL_VH        0x40u   /* Q3 on for >= Q3_SETTLE_MS and VH within 80..115 % of the contract voltage (v2 §3.3) */
#define IL_ALL       0x7Fu

typedef struct {
    uint32_t frame_us, blank_us, burst_us, guard_us;
    uint32_t t_meas_us;        /* start of the ADC burst (TIM3 CC2) */
    uint32_t t_hole_us;        /* end of the carrier window = start of the measurement hole (TIM3 CC1) */
    uint32_t ccr_max_us;       /* effective length of the carrier window (t_hole minus one soft ramp) */
    uint16_t duty_max_pm;      /* effective window / frame in permille: the largest average duty */
} heater_timing_t;

void heater_timing_compute(heater_timing_t *t, uint32_t frame_us, uint32_t blank_us,
                           uint32_t burst_us, uint32_t guard_us, uint32_t ramp_us);
/* average duty (permille of the frame) -> carrier duty (permille of the carrier period) inside the window, capped at 1000 */
uint16_t heater_duty_to_carrier_pm(const heater_timing_t *t, uint16_t duty_pm);
/* the inverse: the average duty a carrier duty gives over a frame */
uint16_t heater_carrier_to_duty_pm(const heater_timing_t *t, uint16_t carrier_pm);
/* pure truth table for the interlocks (build_enabled = HEATER_ENABLED) */
bool heater_allowed_for(uint8_t mask, bool build_enabled);

void heater_init(void);                       /* safe state: output low, Q3 off, no interlock */
const heater_timing_t *heater_timing(void);
void heater_set_interlocks(uint8_t mask);     /* written by the supervisor (main loop) */
uint8_t heater_interlocks(void);
bool heater_allowed(void);
void heater_set_duty_pm(uint16_t duty_pm);    /* clamps; forces off if not allowed or duty == 0 */
void heater_force_off(void);                  /* ISR-safe and idempotent */
bool heater_is_on(void);                      /* the PWM output is handed to the timer */
uint16_t heater_last_duty_pm(void);
uint32_t heater_on_ms(void);                  /* accumulated time with the output enabled */
void heater_tick_1ms(void);                   /* SysTick */

/* Q3 series switch (v2 §3.3). Switching Q3 off also forces the PWM off. Q3 itself opens slowly (tens of ms). */
void heater_q3(bool on);                      /* ISR-safe */
bool heater_q3_on(void);
uint32_t heater_q3_on_ms(void);               /* time since Q3 was switched on (0 while off) */
#endif
