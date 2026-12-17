#ifndef BSP_ADC_H
#define BSP_ADC_H
#include <stdint.h>
#include <stdbool.h>
#include "../config.h"

/* One measurement burst taken in the measurement hole (heater off, v2 §4). 12-bit values, full scale = VDD.
 * Sequence: ADC_BURST_N x T_CH1 (PA0), then VH (PA4), OUT (PA2), NTC (PA5), VREFINT (channel 15). */
typedef struct {
    uint16_t v[ADC_BURST_N];    /* thermocouple amplifier output */
    uint16_t vh;                /* heater supply after Q3, 120k/15k divider */
    uint16_t out;               /* heater output node OUT_CH1, 120k/15k divider */
    uint16_t ntc;               /* cold-junction NTC divider (ratiometric) */
    uint16_t vref;              /* VREFINT (~1.2 V) */
} adc_burst_t;

bool adc_init(void);
void adc_start_burst(void);                 /* from the t_meas interrupt */
bool adc_busy(void);
void control_on_burst(const adc_burst_t *b);/* app: called from the ADC/DMA interrupt when the burst is complete */
#endif
