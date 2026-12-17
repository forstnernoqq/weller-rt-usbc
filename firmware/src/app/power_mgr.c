#include "power_mgr.h"
#include "../drv/pd_sink.h"
#include "../drv/heater.h"
#include "../svc/fault.h"
#include "../svc/log.h"
#include "../lib/fixed.h"
#include "../config.h"

static power_status_t g_st;
static volatile bool g_lost_flag;
static uint32_t g_deadline, g_hold_until, g_good_since, g_change_at;
static uint32_t g_seen_seq;
static bool g_collapse_at_lowest;
static bool g_started;
static bool g_low_by_collapse;          /* LOW_5V after stepping down: stay there until power_retry */

static uint8_t clamp_target(uint8_t v)
{
    if (v >= 15 && PD_MAX_MV < 15000) v = 12;
    if (v >= 12 && PD_MAX_MV < 12000) v = 9;
    if (v > 15) v = 15;
    if (v < 9) v = 9;
    return v;
}

static uint16_t ceiling(void)
{
    uint32_t c = (uint32_t)g_st.target_v * 1000u;
    if (g_st.ceiling_mv && g_st.ceiling_mv < c) c = g_st.ceiling_mv;
    return (uint16_t)c;
}

void power_init(void)
{
    g_st = (power_status_t){ 0 };
    g_st.state = PM_BOOT5V;
    g_st.level_v = 5;
    g_st.target_v = 9;
    g_lost_flag = false;
    g_started = false;
    g_collapse_at_lowest = false;
    g_low_by_collapse = false;
    g_seen_seq = 0;
    pd_sink_init();
    pd_sink_set_max_mv(9000);
}

void power_set_target(uint8_t volts)
{
    const uint8_t t = clamp_target(volts);
    if (t != g_st.target_v) { g_st.target_v = t; g_st.ceiling_mv = 0; g_st.degraded = false; }
    pd_sink_set_max_mv(ceiling());
}

void power_start(uint32_t now)
{
    g_started = true;
    g_st.state = PM_REQUEST;
    g_st.retries = 0;
    g_deadline = now + PM_NEGOTIATE_MS;
}

void power_retry(uint32_t now)
{
    if (g_st.state != PM_LOW_5V) return;
    g_st.ceiling_mv = 0;
    g_st.degraded = false;
    g_st.retries = 0;
    g_low_by_collapse = false;
    pd_sink_set_max_mv(ceiling());
    g_st.state = PM_REQUEST;
    g_deadline = now + PM_NEGOTIATE_MS;
}

/* control ISR: the heater goes off first, everything else follows in power_step */
void power_vh_lost_isr(void)
{
    heater_force_off();
    if (g_st.state == PM_GOOD) {
        g_lost_flag = true;
        fault_raise(FAULT_E05_POWER);
    }
}

bool power_take_collapse_at_lowest(void)
{
    bool r = g_collapse_at_lowest;
    g_collapse_at_lowest = false;
    return r;
}

const power_status_t *power_status(void) { return &g_st; }

bool power_heat_ok(uint32_t now)
{
    return g_st.state == PM_GOOD && g_st.pg_good && g_st.pg_age_ms >= PM_HEAT_SETTLE_MS &&
           (now - g_change_at) >= PM_CHANGE_HOLD_MS && g_st.contract_mv >= PM_MIN_HEAT_MV;
}

void power_pd_task(uint32_t now) { pd_sink_step(now); }

static uint16_t src_max_mv(const pd_sink_status_t *p)
{
    uint16_t m = 0;
    for (uint8_t i = 0; i < p->n_pdo; i++) if (p->pdo[i].mv > m) m = p->pdo[i].mv;
    return m;
}

void power_step(uint32_t now)
{
    const pd_sink_status_t *p = pd_sink_status();
    g_st.src_max_mv = src_max_mv(p);
    g_st.contract_mv = p->contract ? p->contract_mv : 0;
    g_st.contract_ma = p->contract ? p->contract_ma : 0;
    g_st.level_v = p->contract ? (uint8_t)((p->contract_mv + 500u) / 1000u) : 5;
    if (p->contract_seq != g_seen_seq) { g_seen_seq = p->contract_seq; g_change_at = now; g_good_since = now; }
    if (!g_started) return;

    switch (g_st.state) {
    case PM_BOOT5V:
        break;

    case PM_REQUEST:
    case PM_WAIT_PG:
        heater_force_off();                        /* the heater is off while the voltage moves */
        if (p->contract && p->contract_mv >= PM_MIN_HEAT_MV) {
            if (g_st.state == PM_REQUEST) { g_st.state = PM_WAIT_PG; g_good_since = now; }
            else if ((now - g_good_since) >= PM_PG_DEBOUNCE_MS) {
                g_st.state = PM_GOOD;
                g_st.pg_good = true;
                g_st.degraded = p->contract_mv < (uint32_t)g_st.target_v * 1000u;
                fault_clear(FAULT_E05_POWER);
                LOGI("pd", "power good at %u mV (%u mA)", (unsigned)p->contract_mv, (unsigned)p->contract_ma);
            }
        } else if (p->contract && p->n_pdo && pd_select_pdo(p->pdo, p->n_pdo, ceiling()) == p->contract_pos) {
            /* the best the source offers below our ceiling is under 9 V */
            g_st.state = PM_LOW_5V;
            g_st.degraded = true;
            LOGW("pd", "source offers no voltage >= 9 V (max %u mV): heating disabled", (unsigned)g_st.src_max_mv);
        } else if (p->state == PDS_NO_PD || time_reached(now, g_deadline)) {
            g_st.state = PM_LOW_5V;
            g_st.degraded = true;
            LOGW("pd", "no PD contract: 5 V only, heating disabled");
        } else {
            g_st.state = PM_REQUEST;
        }
        break;

    case PM_GOOD: {
        const bool good = p->contract && p->contract_mv >= PM_MIN_HEAT_MV;
        g_st.pg_good = good && (now - g_good_since) >= PM_PG_DEBOUNCE_MS;
        g_st.pg_age_ms = good ? now - g_good_since : 0;
        if (g_lost_flag || !good) {
            const bool collapse = g_lost_flag;
            g_lost_flag = false;
            g_st.pg_good = false;
            g_st.pg_age_ms = 0;
            heater_force_off();
            if (collapse) {
                if (g_st.collapses < 255) g_st.collapses++;
                fault_raise(FAULT_E05_POWER);
                if (g_st.collapses >= 3) fault_latch(FAULT_E05_POWER);
                g_st.at_lowest = (g_st.contract_mv <= PM_MIN_HEAT_MV);
                if (g_st.at_lowest) g_collapse_at_lowest = true;
                g_hold_until = now + PM_LOST_HOLD_MS;
                g_st.state = PM_LOST;
                LOGW("pd", "supply collapsed at %u mV (collapse %u)", (unsigned)g_st.contract_mv, (unsigned)g_st.collapses);
            } else {
                g_st.state = PM_REQUEST;           /* contract renegotiated or lost (soft reset, new caps) */
                g_deadline = now + PM_NEGOTIATE_MS;
                LOGW("pd", "contract changed or lost");
            }
        }
        break;
    }

    case PM_LOST:
        if (time_reached(now, g_hold_until)) {
            if (g_st.retries < PM_RETRIES) { g_st.retries++; g_st.state = PM_REQUEST; g_deadline = now + PM_NEGOTIATE_MS; }
            else g_st.state = PM_STEP_DOWN;
        }
        break;

    case PM_STEP_DOWN: {
        /* ask for the next lower PDO that is still >= 9 V */
        const uint16_t cur = p->contract_mv ? p->contract_mv : (uint16_t)(g_st.target_v * 1000u);
        const uint16_t lower = (uint16_t)(cur > 1000u ? cur - 1000u : 0u);
        const uint8_t pos = pd_select_pdo(p->pdo, p->n_pdo, lower);
        if (p->n_pdo == 0 || p->pdo[pos - 1u].mv < PM_MIN_HEAT_MV) {
            g_st.state = PM_LOW_5V;
            g_st.degraded = true;
            g_low_by_collapse = true;
            LOGW("pd", "no lower voltage left: heating disabled");
        } else {
            g_st.ceiling_mv = p->pdo[pos - 1u].mv;
            pd_sink_set_max_mv(ceiling());
            g_st.degraded = true;
            g_st.retries = 0;
            g_st.state = PM_REQUEST;
            g_deadline = now + PM_NEGOTIATE_MS;
            LOGW("pd", "stepping down to %u mV", (unsigned)g_st.ceiling_mv);
        }
        break;
    }

    case PM_LOW_5V:
        g_st.pg_good = false;
        g_st.pg_age_ms = 0;
        if (!g_low_by_collapse && p->contract && p->contract_mv >= PM_MIN_HEAT_MV) {   /* late capabilities (slow charger) */
            g_st.state = PM_WAIT_PG;
            g_good_since = now;
        }
        break;
    }
}
