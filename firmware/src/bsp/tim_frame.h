#ifndef BSP_TIM_FRAME_H
#define BSP_TIM_FRAME_H
#include <stdint.h>
#include <stdbool.h>

/* Heater timing (v2 §3.2). TIM3 runs the 50 ms control frame with a 1 MHz tick:
 *   0 .. t_hole       the heater output is the 10 kHz carrier of TIM1_CH1 (PB9) at the carrier duty
 *   t_hole            CC1: the output is forced off (pin -> GPIO low) for the measurement hole
 *   t_meas            CC2: the ADC burst starts (frame_on_meas_point)
 *   frame end         update: the next frame starts; the pin goes back to the timer if the output is enabled
 * The carrier duty (permille of the carrier period) is applied at the frame start. Inside the window it follows a soft ramp
 * (CARRIER_RAMP_US, lib/carrier.c) up from 0 and back to 0 before the hole. */
void frame_init(uint32_t frame_us, uint32_t t_hole_us, uint32_t t_meas_us);
void frame_start(void);
void frame_set_carrier_pm(uint16_t pm);     /* 0..1000, takes effect at the next frame start */
void frame_output(bool enable);             /* hand PB9 to the timer from the next frame start / take it back now */
void frame_force_off(void);                 /* ISR-safe: PB9 GPIO low, carrier 0, output disabled */
uint32_t frame_phase_us(void);              /* time since the frame start */
uint32_t frame_counter(void);               /* frames since start */
bool frame_output_enabled(void);

void frame_on_meas_point(void);             /* app: called at t_meas (frame ISR) */
void frame_on_update(void);                 /* app: called at the frame start */
#endif
