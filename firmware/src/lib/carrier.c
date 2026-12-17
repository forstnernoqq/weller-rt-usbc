#include "carrier.h"

uint32_t carrier_ramp_q15(uint32_t phase_us, uint32_t window_us, uint32_t ramp_us)
{
    if (phase_us >= window_us) return 0;
    const uint32_t left = window_us - phase_us;
    const uint32_t d = phase_us < left ? phase_us : left;           /* distance to the nearer edge */
    if (d >= ramp_us) return CARRIER_Q15_ONE;
    const uint32_t x = (d * CARRIER_Q15_ONE) / ramp_us;             /* d < ramp <= 65 ms: fits 32 bits */
    const uint32_t x2 = (x * x) >> 15;
    return (x2 * (3u * CARRIER_Q15_ONE - 2u * x)) >> 15;            /* 3x^2 - 2x^3 */
}

uint16_t carrier_compare(uint32_t period, uint32_t duty_pm, uint32_t env_q15)
{
    if (duty_pm > 1000u) duty_pm = 1000u;
    if (env_q15 > CARRIER_Q15_ONE) env_q15 = CARRIER_Q15_ONE;
    return (uint16_t)((((period * duty_pm) / 1000u) * env_q15) >> 15);   /* period <= 65535 */
}

uint16_t carrier_period(uint16_t *rng, uint32_t nominal)
{
    uint16_t r = *rng ? *rng : 1u;
    r = (uint16_t)(r ^ (uint16_t)(r << 7));                         /* 16-bit xorshift (7, 9, 8): period 65535, never 0 */
    r = (uint16_t)(r ^ (r >> 9));
    r = (uint16_t)(r ^ (uint16_t)(r << 8));
    *rng = r;
    return (uint16_t)(nominal - CARRIER_SPREAD_TICKS + (r & (2u * CARRIER_SPREAD_TICKS - 1u)));
}
