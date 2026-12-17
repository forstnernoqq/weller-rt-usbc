#ifndef FILTER_H
#define FILTER_H
#include <stdint.h>
#include <stdbool.h>

/* Mean of n values after dropping the `trim` lowest and `trim` highest (n <= 16). */
uint16_t filt_trimmed_mean_u16(const uint16_t *v, uint8_t n, uint8_t trim);

/* First-order IIR with alpha = 1 / 2^shift; the first sample initialises the state. */
typedef struct { int32_t y; bool init; } iir_t;
void iir_reset(iir_t *f);
int32_t iir_update(iir_t *f, int32_t x, uint8_t shift);
#endif
