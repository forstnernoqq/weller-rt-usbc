#include "tc_sensor.h"
#include "../config.h"
#include "../lib/fixed.h"

uint16_t tc_sensor_vdd_mv(uint16_t vref12)
{
    if (vref12 < 16) return 0;
    const uint32_t v = ((uint32_t)VREFINT_NOM_MV * 4095u + vref12 / 2u) / vref12;
    return v > 0xFFFFu ? 0xFFFFu : (uint16_t)v;
}

int32_t tc_sensor_pin_uv(uint16_t raw16, uint16_t vdd_mv)
{
    /* uV = raw16 / 65520 * VDD[mV] * 1000 */
    return (int32_t)(((int64_t)raw16 * vdd_mv * 1000 + ADC_OVS_FULL / 2) / ADC_OVS_FULL);
}

int32_t tc_sensor_emf_nv(uint16_t raw16, uint16_t vdd_mv)
{
    /* nV = uV * 1000 / gain, gain = AMP_GAIN_MILLI / 1000  ->  nV = uV * 1e6 / AMP_GAIN_MILLI */
    int64_t pin_uv = tc_sensor_pin_uv(raw16, vdd_mv);
    return sat_i32(div_round_i64(pin_uv * 1000000, AMP_GAIN_MILLI));
}

uint8_t tc_sensor_flags(uint16_t raw16)
{
    uint8_t f = 0;
    if (raw16 >= RAW_OVERRANGE) f |= TCF_OVERRANGE;
    if (raw16 < RAW_UNDERRANGE) f |= TCF_UNDERRANGE;
    return f;
}

uint16_t tc_sensor_sense_mv(uint16_t adc12, uint16_t vdd_mv)
{
    const uint64_t num = (uint64_t)adc12 * vdd_mv * (SENSE_RTOP_OHM + SENSE_RBOT_OHM);
    const uint64_t den = 4095u * (uint64_t)SENSE_RBOT_OHM;
    const uint64_t v = (num + den / 2u) / den;
    return v > 0xFFFFu ? 0xFFFFu : (uint16_t)v;
}

/* ADC value (12 bit, ratiometric) at -30, -25, ... +130 C for 10k B3435 against 10k (interpolation error < 0.15 K) */
#define NTC_T0_C   (-30)
#define NTC_STEP_C 5
static const uint16_t NTC_TAB[] = {
    3813, 3729, 3627, 3507, 3368, 3210, 3037, 2850, 2654, 2451, 2248, 2048, 1854, 1669, 1496, 1337, 1191,
    1059, 940, 834, 740, 657, 584, 519, 462, 412, 368, 329, 295, 265, 238, 215, 194
};
#define NTC_N ((int)(sizeof NTC_TAB / sizeof NTC_TAB[0]))

int32_t tc_sensor_ntc_cdeg(uint16_t adc12)
{
    if (adc12 > NTC_TAB[0] || adc12 < NTC_TAB[NTC_N - 1]) return NTC_INVALID;   /* open (cold end) or shorted (hot end) */
    for (int i = 0; i < NTC_N - 1; i++) {
        if (adc12 <= NTC_TAB[i] && adc12 >= NTC_TAB[i + 1]) {
            const int32_t span = (int32_t)NTC_TAB[i] - NTC_TAB[i + 1];
            const int32_t t0 = (NTC_T0_C + NTC_STEP_C * i) * 100;
            return t0 + (int32_t)(((int32_t)NTC_TAB[i] - adc12) * NTC_STEP_C * 100 + span / 2) / span;
        }
    }
    return NTC_INVALID;
}
