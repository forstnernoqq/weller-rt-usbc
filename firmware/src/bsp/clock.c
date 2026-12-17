#include "clock.h"
#include "board.h"

/* SystemInit (startup) runs the core at 48 MHz from the HSI. SysTick: HCLK, auto-reload at 1 ms (as in WCH's
 * SYSTICK_Interrupt example). A flash erase can stall the CPU for longer than a tick; millis() then lags by the missed ticks,
 * which only stretches software timeouts. */
#define TICKS_PER_MS (SYSCLK_HZ / 1000u)

static volatile uint32_t g_ms;

void clock_init(void)
{
    SystemCoreClockUpdate();
    SysTick->CTLR = 0;
    SysTick->SR = 0;
    SysTick->CNT = 0;
    SysTick->CMP = TICKS_PER_MS - 1u;
    SysTick->CTLR = 0xFu;                                   /* STE | STIE | STCLK = HCLK | STRE (reload at CMP) */
    NVIC_SetPriority(SysTicK_IRQn, 0xE0);                   /* lowest group: never preempts the control interrupts */
    NVIC_EnableIRQ(SysTicK_IRQn);
}

uint32_t millis(void) { return g_ms; }

uint32_t micros(void)
{
    uint32_t ms, cnt;
    do { ms = g_ms; cnt = (uint32_t)SysTick->CNT; } while (ms != g_ms);
    return ms * 1000u + cnt / (TICKS_PER_MS / 1000u);
}

void delay_us(uint32_t us)
{
    /* SysTick counts 0 .. TICKS_PER_MS-1 and reloads: accumulate the differences */
    uint32_t prev = (uint32_t)SysTick->CNT, acc = 0;
    const uint32_t need = us * (TICKS_PER_MS / 1000u);
    while (acc < need) {
        const uint32_t c = (uint32_t)SysTick->CNT;
        acc += (c >= prev) ? c - prev : c + TICKS_PER_MS - prev;
        prev = c;
    }
}

void delay_ms(uint32_t ms) { while (ms--) delay_us(1000u); }

void SysTick_Handler(void) __attribute__((interrupt));
void SysTick_Handler(void)
{
    SysTick->SR = 0;
    g_ms++;
    systick_hook_1ms();
}
