#ifndef CARRIER_H
#define CARRIER_H
#include <stdint.h>

/* Shape of the heater carrier inside a control frame. Pure arithmetic, called from the carrier interrupt (tim_frame.c).
 * Why: a hard stop and start at the measurement hole steps the VH bank 40 times per second, and the ceramic capacitors make that
 * audible as ticking (bring-up log 2026-12-17). */

#define CARRIER_Q15_ONE      32768u
#define CARRIER_SPREAD_TICKS 512u      /* +-10.7 % of the 4800-tick period: 9.0 .. 11.2 kHz */

/* Envelope (0 .. CARRIER_Q15_ONE) at phase_us of a window that ends at window_us: a smoothstep up over ramp_us, flat, and the mirror
 * image down to the end of the window. 0 outside the window. Both ramps together cost exactly ramp_us of heating time. */
uint32_t carrier_ramp_q15(uint32_t phase_us, uint32_t window_us, uint32_t ramp_us);

/* Timer compare value for a period of `period` ticks, a duty in permille and the envelope; never above the period. */
uint16_t carrier_compare(uint32_t period, uint32_t duty_pm, uint32_t env_q15);

/* Next pseudo-random period around `nominal` (nominal > CARRIER_SPREAD_TICKS); the mean is the nominal period. */
uint16_t carrier_period(uint16_t *rng, uint32_t nominal);
#endif
