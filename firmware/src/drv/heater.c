#include "heater.h"
#include "../bsp/gpio.h"
#include "../bsp/tim_frame.h"
#include "../bsp/irq.h"
#include "../lib/fixed.h"

static heater_timing_t g_timing;
static volatile uint8_t g_mask;
static volatile uint16_t g_duty;
static volatile bool g_on;
static volatile uint32_t g_on_ms;
static volatile bool g_q3;
static volatile uint32_t g_q3_ms;

void heater_timing_compute(heater_timing_t *t, uint32_t frame_us, uint32_t blank_us,
                           uint32_t burst_us, uint32_t guard_us, uint32_t ramp_us)
{
    t->frame_us = frame_us;
    t->blank_us = blank_us;
    t->burst_us = burst_us;
    t->guard_us = guard_us;
    t->t_meas_us = frame_us - burst_us - guard_us;
    t->t_hole_us = (t->t_meas_us > blank_us) ? t->t_meas_us - blank_us : 0;
    t->ccr_max_us = (t->t_hole_us > ramp_us) ? t->t_hole_us - ramp_us : 0;      /* ramp up + ramp down = half a ramp each */
    t->duty_max_pm = (uint16_t)((t->ccr_max_us * 1000u) / frame_us);
}

uint16_t heater_duty_to_carrier_pm(const heater_timing_t *t, uint16_t duty_pm)
{
    if (t->ccr_max_us == 0) return 0;
    uint32_t c = ((uint32_t)duty_pm * t->frame_us + t->ccr_max_us / 2u) / t->ccr_max_us;
    return (uint16_t)(c > 1000u ? 1000u : c);
}

uint16_t heater_carrier_to_duty_pm(const heater_timing_t *t, uint16_t carrier_pm)
{
    if (carrier_pm > 1000u) carrier_pm = 1000u;
    return (uint16_t)(((uint32_t)carrier_pm * t->ccr_max_us) / t->frame_us);
}

bool heater_allowed_for(uint8_t mask, bool build_enabled)
{
    return build_enabled && ((mask & IL_ALL) == IL_ALL);
}

void heater_init(void)
{
    heater_timing_compute(&g_timing, FRAME_US, T_BLANK_US, T_BURST_US, T_GUARD_US, CARRIER_RAMP_US);
    g_mask = 0;
    g_duty = 0;
    g_on = false;
    frame_force_off();
    heater_q3(false);
}

const heater_timing_t *heater_timing(void) { return &g_timing; }
void heater_set_interlocks(uint8_t mask) { g_mask = (uint8_t)(mask & IL_ALL); }
uint8_t heater_interlocks(void) { return g_mask; }
bool heater_allowed(void) { return heater_allowed_for(g_mask, HEATER_ENABLED != 0) && g_q3; }
bool heater_is_on(void) { return g_on; }
uint16_t heater_last_duty_pm(void) { return g_duty; }

void heater_force_off(void)
{
    frame_force_off();
    g_duty = 0;
    g_on = false;
}

void heater_set_duty_pm(uint16_t duty_pm)
{
    if (!heater_allowed() || duty_pm == 0) {
        if (g_on || g_duty != 0) heater_force_off();
        return;
    }
    const uint16_t c = heater_duty_to_carrier_pm(&g_timing, duty_pm);
    if (c == 0) {
        heater_force_off();
        return;
    }
    frame_set_carrier_pm(c);               /* applied at the next frame start */
    if (!g_on) {
        frame_output(true);                /* the only place PB9 is handed to the timer */
        g_on = true;
    }
    g_duty = heater_carrier_to_duty_pm(&g_timing, c);
}

void heater_q3(bool on)
{
    uint32_t p = irq_lock();
    if (!on) {
        heater_force_off();                /* never leave the PWM running against an opening Q3 */
        g_q3 = false;
        g_q3_ms = 0;
    } else if (!g_q3) {
        g_q3 = true;
        g_q3_ms = 0;
    }
    gpio_q3(on);
    irq_unlock(p);
}

bool heater_q3_on(void) { return g_q3; }
uint32_t heater_q3_on_ms(void) { return g_q3 ? g_q3_ms : 0; }

uint32_t heater_on_ms(void) { return g_on_ms; }
void heater_tick_1ms(void)
{
    if (g_on) g_on_ms++;
    if (g_q3 && g_q3_ms < 0xFFFFFFFFu) g_q3_ms++;
}
