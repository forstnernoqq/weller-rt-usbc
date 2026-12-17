/* Host implementation of the clock / irq parts of the BSP API. */
#include "sim_core.h"
#include "../bsp/clock.h"
#include "../bsp/irq.h"

static uint64_t g_us;

void sim_time_set_us(uint64_t us) { g_us = us; }
void sim_time_advance_us(uint64_t us) { g_us += us; }
void sim_time_advance_ms(uint32_t ms) { g_us += (uint64_t)ms * 1000u; }
uint64_t sim_time_us(void) { return g_us; }

void clock_init(void) {}
uint32_t millis(void) { return (uint32_t)(g_us / 1000u); }
uint32_t micros(void) { return (uint32_t)g_us; }
void delay_ms(uint32_t ms) { g_us += (uint64_t)ms * 1000u; }
void delay_us(uint32_t us) { g_us += us; }

uint32_t irq_lock(void) { return 0; }
void irq_unlock(uint32_t primask) { (void)primask; }
