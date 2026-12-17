#include "filter.h"

uint16_t filt_trimmed_mean_u16(const uint16_t *v, uint8_t n, uint8_t trim)
{
    uint16_t tmp[16];
    if (n == 0) return 0;
    if (n > 16) n = 16;
    for (uint8_t i = 0; i < n; i++) tmp[i] = v[i];
    /* insertion sort: n is tiny */
    for (uint8_t i = 1; i < n; i++) {
        uint16_t k = tmp[i];
        int8_t j = (int8_t)(i - 1);
        while (j >= 0 && tmp[j] > k) { tmp[j + 1] = tmp[j]; j--; }
        tmp[j + 1] = k;
    }
    if ((uint8_t)(2 * trim) >= n) trim = (uint8_t)((n - 1) / 2);
    uint32_t sum = 0;
    uint8_t cnt = (uint8_t)(n - 2 * trim);
    for (uint8_t i = trim; i < n - trim; i++) sum += tmp[i];
    return (uint16_t)((sum + cnt / 2u) / cnt);
}

void iir_reset(iir_t *f) { f->y = 0; f->init = false; }

int32_t iir_update(iir_t *f, int32_t x, uint8_t shift)
{
    if (!f->init) { f->y = x; f->init = true; return x; }
    f->y += (x - f->y) / (int32_t)(1 << shift);
    return f->y;
}
