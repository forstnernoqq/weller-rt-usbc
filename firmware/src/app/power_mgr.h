#ifndef POWER_MGR_H
#define POWER_MGR_H
#include <stdint.h>
#include <stdbool.h>

/* USB-C PD power management (§6, v2 §2.4) on top of the PD sink in drv/pd_sink.c.
 * "PG good" means: an explicit PD contract is in place (PS_RDY received) and has been stable for PM_PG_DEBOUNCE_MS.
 * "PG lost" means: the contract went away, or VH collapsed while the heater ran (power_vh_lost_isr). */
typedef enum { PM_BOOT5V = 0, PM_REQUEST, PM_WAIT_PG, PM_GOOD, PM_LOST, PM_STEP_DOWN, PM_LOW_5V } pm_state_t;

typedef struct {
    pm_state_t state;
    uint8_t  level_v;          /* contract voltage, whole volts (5 without a contract) */
    uint8_t  target_v;         /* what the user wants */
    bool     pg_good;          /* contract stable for >= 100 ms while in GOOD */
    bool     degraded;         /* running below the target */
    uint8_t  retries;
    uint8_t  collapses;        /* times the supply collapsed while GOOD */
    uint32_t pg_age_ms;
    bool     at_lowest;        /* no lower PDO >= 9 V is left (adaptive duty back-off needed) */
    uint16_t contract_mv, contract_ma;   /* 0 without a contract */
    uint16_t src_max_mv;       /* highest fixed PDO the source offers */
    uint16_t ceiling_mv;       /* highest voltage currently allowed (lowered after collapses) */
} power_status_t;

#define PM_MIN_HEAT_MV      9000u
#define PM_PG_DEBOUNCE_MS    100u
#define PM_NEGOTIATE_MS     4000u    /* no contract >= 9 V within this time after the start: LOW_5V */
#define PM_HEAT_SETTLE_MS    300u    /* contract good for at least this long before the heater may run */
#define PM_CHANGE_HOLD_MS    200u    /* no heating this long after a contract change */
#define PM_LOST_HOLD_MS      500u
#define PM_RETRIES             2

void power_init(void);                         /* starts the PD sink at once: the source expects a request within ~24 ms */
void power_set_target(uint8_t volts);          /* 9, 12 or 15 (clamped to what the build allows) */
void power_start(uint32_t now_ms);             /* the supervisor is ready for power (end of the boot hold) */
void power_retry(uint32_t now_ms);             /* from LOW_5V: try again */
void power_pd_task(uint32_t now_ms);           /* every millisecond: the PD protocol */
void power_step(uint32_t now_ms);              /* every 20 ms */
const power_status_t *power_status(void);
bool power_heat_ok(uint32_t now_ms);           /* the PD interlock of §5.6 */
bool power_take_collapse_at_lowest(void);      /* true once per collapse that happened at the lowest level */
void power_vh_lost_isr(void);                  /* control ISR: VH collapsed while heating -> heater off at once, E05 */
#endif
