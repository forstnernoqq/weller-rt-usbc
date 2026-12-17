#ifndef LED_H
#define LED_H
#include <stdint.h>
#include <stdbool.h>
#include "supervisor.h"

/* Status LED D5 (v2 §6). Pure function of the supervisor state and the time:
 *   BOOT / PD_WAIT  2 Hz, 50 %          HEAT     4 Hz (heating up)      REG   on
 *   STBY            100 ms every 2 s    OFF      30 ms every 3 s        FAULT 8 Hz
 *   UPDATE          on */
bool led_pattern(sup_state_t st, uint32_t now_ms);
#endif
