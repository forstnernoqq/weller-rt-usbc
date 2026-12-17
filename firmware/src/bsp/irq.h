#ifndef BSP_IRQ_H
#define BSP_IRQ_H
#include <stdint.h>
/* Short critical sections (Cortex-M0+ has no exclusive access instructions). */
uint32_t irq_lock(void);
void irq_unlock(uint32_t primask);
#endif
