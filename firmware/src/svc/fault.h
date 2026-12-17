#ifndef FAULT_H
#define FAULT_H
#include <stdint.h>
#include <stdbool.h>

/* Fault registry (§5.6). E01..E09 block the heater; W/I entries are informational. */
typedef enum {
    FAULT_E01_OVERTEMP = 0,
    FAULT_E02_SENSOR,
    FAULT_E03_NOHEAT,
    FAULT_E04_OVERRANGE,
    FAULT_E05_POWER,
    FAULT_E06_VDDA,
    FAULT_E07_MCUHOT,
    FAULT_E08_CONTROL,
    FAULT_E09_FET,            /* v2: heater FET Q2 conducts while off */
    FAULT_W01_EEPROM,
    FAULT_W02_DISPLAY,
    FAULT_I01_WDG,
    FAULT_COUNT
} fault_id_t;

#define FAULT_BLOCKING_MASK 0x000001FFu

void fault_init(void);
void fault_raise(fault_id_t f);          /* sets active; latches E01/E03/E04/E08 */
void fault_latch(fault_id_t f);          /* force-latch (E05 after three events) */
void fault_clear(fault_id_t f);          /* clears the active bit (auto-clear faults) */
bool fault_ack(fault_id_t f);            /* clears a latched fault if its cause is gone */
void fault_ack_all(void);
uint32_t fault_active_mask(void);
uint32_t fault_latched_mask(void);
uint32_t fault_blocking(void);           /* (active | latched) & blocking faults */
bool fault_any_blocking(void);
int fault_first(uint32_t mask);          /* lowest set fault id or -1 */
uint16_t fault_count(fault_id_t f);
const char *fault_code(fault_id_t f);    /* "E01" */
const char *fault_title(fault_id_t f);   /* "OVER TEMP" */
#endif
