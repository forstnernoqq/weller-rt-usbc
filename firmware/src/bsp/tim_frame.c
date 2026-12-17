#include "tim_frame.h"
#include "gpio.h"
#include "board.h"
#include "irq.h"
#include "../config.h"
#include "../lib/carrier.h"

/* TIM1: 10 or 20 kHz carrier, CH1 PWM mode 1 on PB9 (default mapping), CCR and ARR preload. TIM3: 1 MHz frame timer, interrupt only.
 * While the output is on, the TIM1 update interrupt (10 kHz: every carrier period, or every second one at 20 kHz) loads the next
 * compare value (soft ramp, optional spread). It never touches the pin: PB9 is handed over and taken back by TIM3 and frame_force_off() only, so a late or lost
 * carrier interrupt cannot move the measurement hole or keep the heater on.
 * Bit positions as in ch32x035.h / the WCH TIM examples. */
#define CARRIER_ARR   (SYSCLK_HZ / (uint32_t)CARRIER_HZ)   /* 4800 ticks at 10 kHz, 2400 at 20 kHz */

#define TIM_OC1M_PWM1 (TIM_OC1M_2 | TIM_OC1M_1)            /* 110: PWM mode 1 (bit names from ch32x035.h) */

static volatile uint32_t g_frames;
static volatile bool g_out;
static volatile uint16_t g_pm;                           /* carrier duty (permille) for the next frame */
static volatile uint16_t g_pm_now;                       /* ... of the running frame */
static uint32_t g_t_hole;

static void cutoff_init(void);

/* registers are preloaded: the values apply from the next update event */
static void carrier_load(uint32_t phase_us)
{
    uint32_t period = CARRIER_ARR;
#if CARRIER_SPREAD
    static uint16_t rng = 1;
    period = carrier_period(&rng, CARRIER_ARR);
    TIM1->ATRLR = (uint16_t)(period - 1u);
#endif
    TIM1->CH1CVR = carrier_compare(period, g_pm_now, carrier_ramp_q15(phase_us, g_t_hole, CARRIER_RAMP_US));
}

static void carrier_stop(void)
{
    TIM1->DMAINTENR = 0;
    TIM1->CH1CVR = 0;
}

void frame_init(uint32_t frame_us, uint32_t t_hole_us, uint32_t t_meas_us)
{
    g_t_hole = t_hole_us;
    RCC->APB2PCENR |= RCC_TIM1EN;
    RCC->APB1PCENR |= RCC_TIM3EN;

    /* TIM1 carrier: output stays low (CCR 0) and the pin is a GPIO until frame_output(true) */
    TIM1->CTLR1 = 0;
    TIM1->PSC = 0;
    TIM1->ATRLR = (uint16_t)(CARRIER_ARR - 1u);
    TIM1->RPTCR = (uint16_t)(CARRIER_HZ / CARRIER_UPDATE_HZ - 1);   /* loaded by the UG below */
    TIM1->CH1CVR = 0;
    TIM1->CHCTLR1 = TIM_OC1M_PWM1 | TIM_OC1PE;
    TIM1->CCER = TIM_CC1E;                               /* active high */
    TIM1->BDTR = TIM_MOE;
    TIM1->SWEVGR = TIM_UG;
    TIM1->INTFR = 0;
    TIM1->DMAINTENR = 0;
    TIM1->CTLR1 = TIM_ARPE | TIM_CEN;
    NVIC_SetPriority(TIM1_UP_IRQn, 0xA0);                /* group 1 like TIM3: neither preempts the other, TIM3 goes first */
    NVIC_EnableIRQ(TIM1_UP_IRQn);
    cutoff_init();

    /* TIM3 frame: CC1 = start of the hole, CC2 = ADC burst, update = next frame */
    TIM3->CTLR1 = 0;
    TIM3->PSC = (uint16_t)(SYSCLK_HZ / 1000000u - 1u);
    TIM3->ATRLR = (uint16_t)(frame_us - 1u);
    TIM3->CH1CVR = (uint16_t)t_hole_us;
    TIM3->CH2CVR = (uint16_t)t_meas_us;
    TIM3->CHCTLR1 = 0;                                   /* frozen compare: interrupts only, no pins */
    TIM3->CCER = 0;
    TIM3->SWEVGR = TIM_UG;
    TIM3->INTFR = 0;
    TIM3->DMAINTENR = TIM_UIE | TIM_CC1IE | TIM_CC2IE;
    NVIC_SetPriority(TIM3_IRQn, 0x80);                   /* group 1 (only USB PD preempts it) */
    NVIC_EnableIRQ(TIM3_IRQn);
    g_frames = 0;
    g_out = false;
    g_pm = g_pm_now = 0;
}

void frame_start(void) { TIM3->CTLR1 = TIM_ARPE | TIM_CEN; }

void frame_set_carrier_pm(uint16_t pm)
{
    if (pm > 1000u) pm = 1000u;
    g_pm = pm;
}

/* call with interrupts locked */
static void carrier_begin(uint32_t phase_us)
{
    g_pm_now = g_pm;
    carrier_load(phase_us);
    TIM1->INTFR = (uint16_t)~TIM_UIF;
    TIM1->DMAINTENR = TIM_UIE;
    gpio_heater_to_timer();                              /* the only place PB9 is handed to the timer */
}

void frame_output(bool enable)
{
    if (!enable) { frame_force_off(); return; }
    const uint32_t m = irq_lock();
    g_out = true;
    const uint32_t phase = TIM3->CNT;
    if (phase + 500u < g_t_hole) carrier_begin(phase);  /* inside the carrier window: start now, else at the next frame */
    irq_unlock(m);
}

void frame_force_off(void)
{
    const uint32_t m = irq_lock();
    g_out = false;
    gpio_heater_force_low();                             /* PB9 -> GPIO output low (instant) */
    carrier_stop();
    g_pm = g_pm_now = 0;
    irq_unlock(m);
}

uint32_t frame_phase_us(void) { return TIM3->CNT; }
uint32_t frame_counter(void) { return g_frames; }
bool frame_output_enabled(void) { return g_out; }

void TIM3_IRQHandler(void) __attribute__((interrupt));
void TIM3_IRQHandler(void)
{
    const uint16_t sr = TIM3->INTFR;
    if (sr & TIM_CC1IF) {                                /* measurement hole: output off, whatever the carrier does */
        TIM3->INTFR = (uint16_t)~TIM_CC1IF;
        gpio_heater_force_low();
        carrier_stop();
    }
    if (sr & TIM_CC2IF) {
        TIM3->INTFR = (uint16_t)~TIM_CC2IF;
        frame_on_meas_point();
    }
    if (sr & TIM_UIF) {
        TIM3->INTFR = (uint16_t)~TIM_UIF;
        g_frames++;
        const uint32_t m = irq_lock();                   /* USB PD may preempt and force the heater off */
        if (g_out && g_pm != 0) carrier_begin(0);
        irq_unlock(m);
        frame_on_update();
    }
}

/* CARRIER_UPDATE_HZ while the output is on */
void TIM1_UP_IRQHandler(void) __attribute__((interrupt));
void TIM1_UP_IRQHandler(void)
{
    TIM1->INTFR = (uint16_t)~TIM_UIF;
    const uint32_t m = irq_lock();
    if (g_out) carrier_load(TIM3->CNT); else carrier_stop();   /* the envelope is 0 once the hole has started */
    irq_unlock(m);
}

/* ---- optional hardware over-temperature cutoff (v2 §2.4, HW_CUTOFF) -------------------------------------------------
 * CMP1: + = PA0 (T_CH1), - = PC3 (CMP_TH, R41/R42 divider), output on PA1. With JP2 closed PA1 reaches pin 16 (PB1/PB5), which
 * is used as TIM1's break input: active high, no automatic output enable, so a trip stays latched (MOE = 0) until reset. */
#if HW_CUTOFF
#include "ch32x035_opa.h"
static void cutoff_init(void)
{
    OPA_CMP_Unlock();
    CMP_InitTypeDef c = { 0 };
    c.CMP_NUM = CMP1;
    c.Mode = OUT_IO0;                                    /* output to PA1, as WCH's OPA/CMP example */
    c.NSEL = CMP_CHN0;                                   /* PC3 */
    c.PSEL = CMP_CHP2;                                   /* PA0 (as in the example: "CMP1_P1--PA0") [verify] */
    c.HYEN = CMP_HYEN2;
    OPA_CMP_Init(&c);
    OPA_CMP_Cmd(CMP1, ENABLE);
    gpio_cfg_pin(GPIOA, 1, CFG_AF);
    TIM1->BDTR = TIM_MOE | TIM_BKE | TIM_BKP;
}
#else
static void cutoff_init(void) {}
#endif
