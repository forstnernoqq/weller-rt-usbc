#include "fault.h"
#include "../bsp/irq.h"

static volatile uint32_t g_active;
static volatile uint32_t g_latched;
static uint16_t g_count[FAULT_COUNT];

static const char *const CODE[FAULT_COUNT] = {
    "E01", "E02", "E03", "E04", "E05", "E06", "E07", "E08", "E09", "W01", "W02", "I01"
};
static const char *const TITLE[FAULT_COUNT] = {
    "OVER TEMP", "SENSOR/TIP", "NO HEAT", "OVER RANGE", "POWER LOST", "VDDA", "MCU HOT",
    "CONTROL", "FET SHORT", "STORAGE", "DISPLAY", "WDG RESET"
};

#define LATCH_ON_RAISE ((1u << FAULT_E01_OVERTEMP) | (1u << FAULT_E03_NOHEAT) | \
                        (1u << FAULT_E04_OVERRANGE) | (1u << FAULT_E08_CONTROL) | \
                        (1u << FAULT_E09_FET))

void fault_init(void)
{
    g_active = 0;
    g_latched = 0;
    for (int i = 0; i < FAULT_COUNT; i++) g_count[i] = 0;
}

void fault_raise(fault_id_t f)
{
    if ((unsigned)f >= FAULT_COUNT) return;
    uint32_t b = 1u << f;
    uint32_t m = irq_lock();
    if (!(g_active & b) && g_count[f] != 0xFFFFu) g_count[f]++;
    g_active |= b;
    if (LATCH_ON_RAISE & b) g_latched |= b;
    irq_unlock(m);
}

void fault_latch(fault_id_t f)
{
    if ((unsigned)f >= FAULT_COUNT) return;
    uint32_t m = irq_lock();
    g_latched |= 1u << f;
    irq_unlock(m);
}

void fault_clear(fault_id_t f)
{
    if ((unsigned)f >= FAULT_COUNT) return;
    uint32_t m = irq_lock();
    g_active &= ~(1u << f);
    irq_unlock(m);
}

bool fault_ack(fault_id_t f)
{
    if ((unsigned)f >= FAULT_COUNT) return false;
    bool ok = false;
    uint32_t m = irq_lock();
    if (!(g_active & (1u << f))) { g_latched &= ~(1u << f); ok = true; }
    irq_unlock(m);
    return ok;
}

void fault_ack_all(void)
{
    for (int i = 0; i < FAULT_COUNT; i++) (void)fault_ack((fault_id_t)i);
}

uint32_t fault_active_mask(void) { return g_active; }
uint32_t fault_latched_mask(void) { return g_latched; }
uint32_t fault_blocking(void) { return (g_active | g_latched) & FAULT_BLOCKING_MASK; }
bool fault_any_blocking(void) { return fault_blocking() != 0; }

int fault_first(uint32_t mask)
{
    for (int i = 0; i < FAULT_COUNT; i++) if (mask & (1u << i)) return i;
    return -1;
}

uint16_t fault_count(fault_id_t f) { return ((unsigned)f < FAULT_COUNT) ? g_count[f] : 0; }
const char *fault_code(fault_id_t f) { return ((unsigned)f < FAULT_COUNT) ? CODE[f] : "???"; }
const char *fault_title(fault_id_t f) { return ((unsigned)f < FAULT_COUNT) ? TITLE[f] : "?"; }
