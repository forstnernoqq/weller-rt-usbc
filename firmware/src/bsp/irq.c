#include "irq.h"
#include "board.h"

/* Global interrupt enable is mstatus.MIE (bit 3). Nesting (INTSYSCR, startup) only lets a higher preemption group interrupt
 * an ISR; this section blocks everything. */
uint32_t irq_lock(void)
{
    uint32_t m;
    __asm volatile ("csrrci %0, mstatus, 8" : "=r"(m) : : "memory");
    return m;
}

void irq_unlock(uint32_t m)
{
    if (m & 8u) __asm volatile ("csrsi mstatus, 8" : : : "memory");
}
