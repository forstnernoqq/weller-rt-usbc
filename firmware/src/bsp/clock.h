#ifndef BSP_CLOCK_H
#define BSP_CLOCK_H
#include <stdint.h>
void clock_init(void);          /* 48 MHz HSI (set by SystemInit), SysTick 1 kHz */
uint32_t millis(void);
uint32_t micros(void);
void delay_ms(uint32_t ms);     /* boot-time only (busy wait) */
void delay_us(uint32_t us);     /* short busy wait (PD PHY, software I2C) */
void systick_hook_1ms(void);    /* implemented by the application; called from the SysTick ISR */
#endif
