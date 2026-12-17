#ifndef BSP_BOARD_H
#define BSP_BOARD_H
/* WRT v2 board, CH32X035G8U6 (QFN28). Register-level constants for the BSP; the pin functions are listed in gpio.h. */
#include "ch32x035.h"

#define SYSCLK_HZ        48000000u          /* HSI 48 MHz (system_ch32x035.c: SYSCLK_FREQ_48MHz_HSI), HCLK = SYSCLK */

#define PIN_HEATER       9u                 /* PB9 = TIM1_CH1 (default mapping) */
#define PIN_Q3           0u                 /* PB0 */
#define PIN_LED          6u                 /* PA6 */
#define PIN_OLED_RST     12u                /* PB12 */
#define PIN_SDA          3u                 /* PB3 */
#define PIN_SCL          4u                 /* PB4 */
#define PIN_BTN1_DOWN    6u                 /* PB6, SW1: "+" with the default SWAP +/- = ON */
#define PIN_BTN2_OK      7u                 /* PB7, SW2 (middle): OK / menu */
#define PIN_BTN3_UP      8u                 /* PB8, SW3: "-" with the default SWAP +/- = ON */
#define PIN_UART_TX      10u                /* PB10 = USART1_TX (default mapping) */
#define PIN_UART_RX      11u                /* PB11 = USART1_RX */

/* GPIO configuration nibbles (MODE[1:0] | CNF[3:2]; see GPIO_Init in ch32x035_gpio.c) */
#define CFG_AIN    0x0u
#define CFG_FLOAT  0x4u
#define CFG_PULL   0x8u                     /* pull-up or pull-down, selected by OUTDR */
#define CFG_OUT    0x1u                     /* push-pull output */
#define CFG_AF     0x9u                     /* alternate function push-pull */

/* GPIO helpers with shadowed configuration registers (gpio.c): on some silicon revisions CFGHR cannot be read back
 * (ch32x035_gpio.c keeps shadows for that reason), so a configuration register is never read-modify-written. */
void gpio_cfg_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t nibble);
#endif
