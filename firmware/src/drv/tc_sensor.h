#ifndef TC_SENSOR_H
#define TC_SENSOR_H
#include <stdint.h>
#include <stdbool.h>

#define TCF_OVERRANGE  0x01u    /* raw value close to full scale (also: no tip, the input bias pulls it up) */
#define TCF_UNDERRANGE 0x02u    /* raw value at the amplifier's floor (normal at ambient) */
#define TCF_CJ_BAD     0x04u    /* cold-junction NTC open or shorted */
#define NTC_INVALID    INT32_MIN

/* VDD (= ADC reference) in mV from a 12-bit VREFINT conversion, with the nominal 1.2 V (no calibration value exists). */
uint16_t tc_sensor_vdd_mv(uint16_t vref12);
/* Pin voltage in uV for a raw value on the 16 x 4095 scale. */
int32_t tc_sensor_pin_uv(uint16_t raw16, uint16_t vdd_mv);
/* Uncalibrated EMF at the thermocouple input in nV (pin voltage / amplifier gain). */
int32_t tc_sensor_emf_nv(uint16_t raw16, uint16_t vdd_mv);
uint8_t tc_sensor_flags(uint16_t raw16);
/* Voltage at a 120k/15k sense divider input (VH, OUT) in mV, from a 12-bit value. */
uint16_t tc_sensor_sense_mv(uint16_t adc12, uint16_t vdd_mv);
/* Cold-junction NTC (10k B3435, low side, 10k to VDD) in 0.01 C from a 12-bit value; NTC_INVALID outside -30 .. +130 C. */
int32_t tc_sensor_ntc_cdeg(uint16_t adc12);
#endif
