#include "buttons.h"
#include "../bsp/gpio.h"
#include "../lib/fixed.h"

#define QSIZE 16

typedef struct {
    uint8_t  count;         /* consecutive samples that differ from the stable level */
    bool     down;          /* debounced level */
    uint32_t t_press;
    uint32_t t_next_rep;
    bool     long_fired;
    bool     repeating;
} btn_state_t;

static btn_state_t g_b[BTN_COUNT];
static btn_event_t g_q[QSIZE];
static uint8_t g_qh, g_qt;
static bool g_combo_armed, g_combo_fired;
static uint32_t g_combo_t0;

static const uint8_t BITS[BTN_COUNT] = { BTN_OK_BIT, BTN_UP_BIT, BTN_DOWN_BIT };

static void push(uint8_t btn, uint8_t type, uint8_t mult)
{
    uint8_t n = (uint8_t)((g_qh + 1u) % QSIZE);
    if (n == g_qt) return;                  /* queue full: drop */
    g_q[g_qh].btn = btn; g_q[g_qh].type = type; g_q[g_qh].mult = mult;
    g_qh = n;
}

void buttons_init(void)
{
    for (int i = 0; i < BTN_COUNT; i++) g_b[i] = (btn_state_t){ 0 };
    g_qh = g_qt = 0;
    g_combo_armed = g_combo_fired = false;
}

bool buttons_pop(btn_event_t *e)
{
    if (g_qt == g_qh) return false;
    *e = g_q[g_qt];
    g_qt = (uint8_t)((g_qt + 1u) % QSIZE);
    return true;
}

bool buttons_is_down(btn_id_t b) { return g_b[b].down; }

void buttons_sample(uint8_t raw, uint32_t now)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        btn_state_t *s = &g_b[i];
        const bool level = (raw & BITS[i]) != 0;
        if (level == s->down) {
            s->count = 0;
        } else if (++s->count >= BTN_DEBOUNCE_SAMPLES) {
            s->count = 0;
            s->down = level;
            if (level) {
                s->t_press = now;
                s->long_fired = false;
                s->repeating = false;
                s->t_next_rep = now + BTN_REPEAT_START_MS;
                push((uint8_t)i, BTN_EVT_PRESS, 1);
            } else {
                const uint32_t held = now - s->t_press;
                if (!s->long_fired && !s->repeating && held < BTN_SHORT_MAX_MS)
                    push((uint8_t)i, BTN_EVT_SHORT, 1);
                push((uint8_t)i, BTN_EVT_RELEASE, 1);
            }
        }

        if (s->down) {
            const uint32_t held = now - s->t_press;
            if (i == BTN_OK) {
                if (!s->long_fired && held >= BTN_LONG_MS) { s->long_fired = true; push((uint8_t)i, BTN_EVT_LONG, 1); }
            } else {
                if (!s->long_fired && held >= BTN_LONG_MS) { s->long_fired = true; push((uint8_t)i, BTN_EVT_LONG, 1); }
                while (time_reached(now, s->t_next_rep)) {
                    s->repeating = true;
                    uint8_t mult = held >= BTN_REPEAT_X4_MS ? 4 : (held >= BTN_REPEAT_X2_MS ? 2 : 1);
                    push((uint8_t)i, BTN_EVT_REPEAT, mult);
                    s->t_next_rep += BTN_REPEAT_PERIOD_MS;
                    if (time_reached(now, s->t_next_rep)) s->t_next_rep = now + BTN_REPEAT_PERIOD_MS;
                }
            }
        }
    }

    /* UP + DOWN together for 1 s */
    if (g_b[BTN_UP].down && g_b[BTN_DOWN].down) {
        if (!g_combo_armed) { g_combo_armed = true; g_combo_fired = false; g_combo_t0 = now; }
        else if (!g_combo_fired && (now - g_combo_t0) >= BTN_COMBO_MS) {
            g_combo_fired = true;
            push(BTN_UP, BTN_EVT_COMBO_UD_LONG, 1);
        }
    } else {
        g_combo_armed = false;
    }
}
