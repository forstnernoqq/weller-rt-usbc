#ifndef BSP_GPIO_H
#define BSP_GPIO_H
#include <stdint.h>
#include <stdbool.h>

/* Pin map of the WRT v2 board (CH32X035G8U6, QFN28; v2 §8, checked against the routed board 2026-11-22):
 *   PB9  FET_PWM  TIM1_CH1 -> Q1 -> Q2 (heater on = high; R25 pulls the gate low)
 *   PB0  Q3_EN    -> Q4 -> Q3 series switch (on = high; R27 pull-down)
 *   PA6  LED_DRV  red LED via 470R (on = high)
 *   PB12 OLED_nRES (R12 10k pull-up, C37 100n)
 *   PB3/PB4  SDA/SCL, software I2C (4k7 pull-ups R3/R5)
 *   PB6/PB7/PB8  BTN1 (DOWN) / BTN2 (OK, middle) / BTN3 (UP), active low, 4k7 pull-ups + 100n
 *   PB10/PB11 USART1 TX/RX (J4), PC14/PC15 CC1/CC2, PC16/PC17 USB D-/D+, PC18/PC19 SWDIO/SWCLK
 *   PA0 T_CH1 (ADC0, CMP1+), PA2 OUT_SENSE (ADC2), PA4 VH_SENSE (ADC4), PA5 NTC_SENSE (ADC5), PC3 CMP_TH (CMP1-), PA1 CMP_OUT
 *   PB1/PB5 bonded on pin 16 = T1BK (JP2 to CMP_OUT): never outputs. PA3, PA7, PC0 unused. */

#define BTN_OK_BIT   0x01u   /* BTN2, PB7 */
#define BTN_UP_BIT   0x02u   /* BTN3, PB8 */
#define BTN_DOWN_BIT 0x04u   /* BTN1, PB6 */

/* Safe state: heater pin low, Q3 off, LED off, OLED reset released, buttons inputs, unused pins pulled down. */
void gpio_init_safe(void);

void gpio_heater_force_low(void);      /* PB9 -> GPIO output low; ISR-safe, idempotent */
void gpio_heater_to_timer(void);       /* hand PB9 to TIM1_CH1 */

void gpio_q3(bool on);                 /* Q3 series switch (via Q4); ISR-safe */
bool gpio_q3_is_on(void);
void gpio_led(bool on);
void gpio_oled_reset(bool asserted);   /* drive RES# low (true) or high (false) */
uint8_t gpio_buttons_raw(void);        /* BTN_*_BIT set while pressed */
#endif
