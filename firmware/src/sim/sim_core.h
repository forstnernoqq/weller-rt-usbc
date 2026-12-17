#ifndef SIM_CORE_H
#define SIM_CORE_H
#include <stdint.h>
/* Host-side control of the fake time base and critical sections. */
void sim_time_set_us(uint64_t us);
void sim_time_advance_us(uint64_t us);
void sim_time_advance_ms(uint32_t ms);
uint64_t sim_time_us(void);
#endif
