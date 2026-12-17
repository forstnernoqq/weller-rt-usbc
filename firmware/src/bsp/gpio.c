#include "gpio.h"
#include "board.h"
#include "irq.h"
#include "../config.h"

/* Shadows of the configuration registers of ports A, B, C (CFGLR pins 0-7, CFGHR pins 8-15). Port C pins 16-19 (USB, SDI)
 * are never touched. Every configuration write goes through gpio_cfg_pin(), which writes the whole register from its shadow. */
static uint32_t g_cfg[3][2];
static volatile bool g_q3_on;

static int port_idx(GPIO_TypeDef *p) { return p == GPIOA ? 0 : (p == GPIOB ? 1 : 2); }

void gpio_cfg_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t nibble)
{
    const int i = port_idx(port);
    const int hi = pin >= 8u;
    const uint32_t sh = (pin & 7u) * 4u;
    const uint32_t m = irq_lock();
    g_cfg[i][hi] = (g_cfg[i][hi] & ~(0xFu << sh)) | ((nibble & 0xFu) << sh);
    if (hi) port->CFGHR = g_cfg[i][1]; else port->CFGLR = g_cfg[i][0];
    irq_unlock(m);
}

static uint32_t nib(uint32_t v, uint32_t pin) { return v << ((pin & 7u) * 4u); }

void gpio_init_safe(void)
{
    RCC->APB2PCENR |= RCC_IOPAEN | RCC_IOPBEN | RCC_IOPCEN | RCC_AFIOEN;

    /* output levels first, so that a pin switched to output starts at the safe level */
    GPIOB->BCR = (1u << PIN_HEATER) | (1u << PIN_Q3) | (1u << PIN_SDA) | (1u << PIN_SCL);
    GPIOB->BSHR = (1u << PIN_OLED_RST) | (1u << 1) | (1u << 5) | (1u << 2) | (1u << 13) | (1u << 14) | (1u << 15);   /* pull-ups */
    GPIOA->BCR = (1u << PIN_LED) | (1u << 3) | (1u << 7) | 0xFF00u;                                                       /* pull-downs */
    GPIOC->BSHR = (1u << 0);                                                                                              /* PC0 pull-up */

    /* port A: PA0 T_CH1, PA2 OUT, PA4 VH, PA5 NTC analog; PA1 CMP_OUT (analog unless the cutoff drives it); PA6 LED out low;
     * PA3, PA7 unused (pull-down: not used for anything analog, datasheet lot erratum); PA8..15 not bonded (pull-down) */
    g_cfg[0][0] = nib(CFG_AIN, 0) | nib(CFG_AIN, 1) | nib(CFG_AIN, 2) | nib(CFG_PULL, 3) | nib(CFG_AIN, 4) | nib(CFG_AIN, 5) |
                  nib(CFG_OUT, PIN_LED) | nib(CFG_PULL, 7);
    g_cfg[0][1] = 0x88888888u;
    /* port B: PB0 Q3 out low; PB1/PB5 (pin 16, T1BK) pull-up inputs, never outputs (bonded together); PB2 n.c. pull-up;
     * PB3/PB4 software I2C released (inputs, external 4k7); PB6..8 buttons (external pull-ups); PB9 heater out low;
     * PB10 USART1 TX (AF), PB11 RX input; PB12 OLED RES# out high; PB13..15 n.c. pull-up */
    g_cfg[1][0] = nib(CFG_OUT, 0) | nib(CFG_PULL, 1) | nib(CFG_PULL, 2) | nib(CFG_FLOAT, PIN_SDA) | nib(CFG_FLOAT, PIN_SCL) |
                  nib(CFG_PULL, 5) | nib(CFG_FLOAT, PIN_BTN1_DOWN) | nib(CFG_FLOAT, PIN_BTN2_OK);
    g_cfg[1][1] = nib(CFG_FLOAT, PIN_BTN3_UP) | nib(CFG_OUT, PIN_HEATER) | nib(CFG_AF, PIN_UART_TX) | nib(CFG_FLOAT, PIN_UART_RX) |
                  nib(CFG_OUT, PIN_OLED_RST) | nib(CFG_PULL, 13) | nib(CFG_PULL, 14) | nib(CFG_PULL, 15);
    /* port C: PC0 n.c. pull-up, PC3 CMP_TH analog, PC14/PC15 CC1/CC2 (USBPD), the rest not bonded (pull-up) */
    g_cfg[2][0] = 0x88888888u;
    g_cfg[2][0] = (g_cfg[2][0] & ~(0xFu << 12)) | nib(CFG_AIN, 3);
    g_cfg[2][1] = 0x88888888u;
    g_cfg[2][1] = (g_cfg[2][1] & ~(0xFFu << 24)) | nib(CFG_FLOAT, 14) | nib(CFG_FLOAT, 15);
    GPIOC->BSHR = 0x3FF6u & ~((1u << 3) | (1u << 14) | (1u << 15));

    GPIOB->CFGHR = g_cfg[1][1];                             /* PB9 (heater) first */
    GPIOB->CFGLR = g_cfg[1][0];
    GPIOA->CFGLR = g_cfg[0][0];
    GPIOA->CFGHR = g_cfg[0][1];
    GPIOC->CFGLR = g_cfg[2][0];
    GPIOC->CFGHR = g_cfg[2][1];
    g_q3_on = false;
}

void gpio_heater_force_low(void)
{
    GPIOB->BCR = 1u << PIN_HEATER;
    gpio_cfg_pin(GPIOB, PIN_HEATER, CFG_OUT);
}

void gpio_heater_to_timer(void)
{
    gpio_cfg_pin(GPIOB, PIN_HEATER, CFG_AF);
}

void gpio_q3(bool on)
{
    if (on) GPIOB->BSHR = 1u << PIN_Q3; else GPIOB->BCR = 1u << PIN_Q3;
    g_q3_on = on;
}

bool gpio_q3_is_on(void) { return g_q3_on; }

void gpio_led(bool on) { if (on) GPIOA->BSHR = 1u << PIN_LED; else GPIOA->BCR = 1u << PIN_LED; }

void gpio_oled_reset(bool asserted) { if (asserted) GPIOB->BCR = 1u << PIN_OLED_RST; else GPIOB->BSHR = 1u << PIN_OLED_RST; }

uint8_t gpio_buttons_raw(void)
{
    const uint32_t in = GPIOB->INDR;
    uint8_t r = 0;
    if (!(in & (1u << PIN_BTN2_OK))) r |= BTN_OK_BIT;
    if (!(in & (1u << PIN_BTN3_UP))) r |= BTN_UP_BIT;
    if (!(in & (1u << PIN_BTN1_DOWN))) r |= BTN_DOWN_BIT;
    return r;
}
