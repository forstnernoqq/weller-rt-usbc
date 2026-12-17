#ifndef QUIET_H
#define QUIET_H
#include <stdint.h>
#include <stdbool.h>
/* I2C quiet window (§3.5 rule 7, §5.4): do not start an I2C transaction that would overlap the ADC
 * burst window [t_meas - 0.3 ms, t_meas + t_burst + 0.3 ms]. `dur_us` is the expected duration. */
bool quiet_allows(uint32_t dur_us);
#endif
