#ifndef BUTTONS_H
#define BUTTONS_H
#include <stdint.h>
#include <stdbool.h>

/* Debounce, press classification and auto-repeat (§7.2). Sample every 5 ms. */
typedef enum { BTN_OK = 0, BTN_UP = 1, BTN_DOWN = 2, BTN_COUNT = 3 } btn_id_t;
typedef enum {
    BTN_EVT_PRESS = 1,       /* debounced press */
    BTN_EVT_SHORT,           /* released after < 600 ms, no repeat started */
    BTN_EVT_LONG,            /* held >= 800 ms (fires once) */
    BTN_EVT_REPEAT,          /* UP/DOWN only: every 100 ms after 500 ms; `mult` = 1, 2 or 4 */
    BTN_EVT_RELEASE,
    BTN_EVT_COMBO_UD_LONG    /* UP + DOWN held together for 1 s */
} btn_evt_type_t;

typedef struct { uint8_t btn; uint8_t type; uint8_t mult; } btn_event_t;

#define BTN_DEBOUNCE_SAMPLES 4        /* x 5 ms = 20 ms */
#define BTN_SHORT_MAX_MS     600u
#define BTN_LONG_MS          800u
#define BTN_REPEAT_START_MS  500u
#define BTN_REPEAT_PERIOD_MS 100u
#define BTN_REPEAT_X2_MS     1500u
#define BTN_REPEAT_X4_MS     3000u
#define BTN_COMBO_MS         1000u

void buttons_init(void);
/* Feed a raw sample (BTN_*_BIT set = pressed). Call every 5 ms. */
void buttons_sample(uint8_t raw, uint32_t now_ms);
bool buttons_pop(btn_event_t *e);
bool buttons_is_down(btn_id_t b);
#endif
