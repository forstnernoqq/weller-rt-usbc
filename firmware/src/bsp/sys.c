#include "sys.h"
#include "gpio.h"
#include "board.h"
#include "irq.h"
#include "ch32x035_flash.h"
#include "ch32x035_iwdg.h"

#define ADDR_UID       0x1FFFF7E8u           /* 96-bit unique id (ESIG UNIID1..3) [verify in the reference manual] */
#define STATR_BOOT_MODE (1u << 14)            /* FLASH_STATR: start in the system bootloader after a software reset */

reset_cause_t sys_reset_cause(void)
{
    const uint32_t f = RCC->RSTSCKR;
    reset_cause_t c = RST_OTHER;
    if (f & RCC_PORRSTF) c = RST_POWER;
    else if (f & RCC_IWDGRSTF) c = RST_IWDG;
    else if (f & RCC_SFTRSTF) c = RST_SOFT;
    else if (f & RCC_PINRSTF) c = RST_PIN;                 /* the QFN28 has no NRST pin; the debugger can still cause it */
    RCC->RSTSCKR |= RCC_RMVF;
    return c;
}

const char *sys_reset_cause_str(reset_cause_t c)
{
    static const char *const N[] = { "POWER", "PIN", "IWDG", "SOFT", "BOR", "OTHER" };
    return N[(unsigned)c <= RST_OTHER ? c : RST_OTHER];
}

static void outputs_safe(void)
{
    gpio_heater_force_low();
    TIM1->CH1CVR = 0;
    gpio_q3(false);
}

void sys_reset(void)
{
    (void)irq_lock();
    outputs_safe();
    NVIC_SystemReset();
    for (;;) {}
}

void wdg_init(void)
{
    /* LSI (~128 kHz on this family) / 128 = ~1 kHz, 500 counts = ~0.5 s [verify the LSI frequency at bring-up] */
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);
    IWDG_SetPrescaler(IWDG_Prescaler_128);
    IWDG_SetReload(500);
    IWDG_ReloadCounter();
    IWDG_Enable();
}

void wdg_feed(void) { IWDG_ReloadCounter(); }

void sys_uid(uint8_t out[12])
{
    const volatile uint8_t *p = (const volatile uint8_t *)ADDR_UID;
    for (int i = 0; i < 12; i++) out[i] = p[i];
}

void sys_wfi(void) { __WFI(); }

/* USB update mode: the ROM bootloader (USB ISP on PC16/PC17, "wchisp") is selected for the next software reset through
 * FLASH_STATR.BOOT_MODE (WCH: SystemReset_StartMode). The IWDG keeps running in the bootloader if it was started: whether the ROM
 * bootloader feeds it is not documented [verify]; if the board resets out of the bootloader after ~0.5 s, use the BOOT pads (JP1). */
void sys_enter_bootloader(void)
{
    (void)irq_lock();
    outputs_safe();
    NVIC_DisableIRQ(USBPD_IRQn);
    SystemReset_StartMode(Start_Mode_BOOT);
    NVIC_SystemReset();
    for (;;) {}
}

void sys_boot_mode_clear(void)
{
    if (FLASH->STATR & STATR_BOOT_MODE) SystemReset_StartMode(Start_Mode_USER);
}

/* Last line of defence: any exception drops the heater and Q3 and resets (R25/R27 hold the gates meanwhile). */
void HardFault_Handler(void) __attribute__((interrupt));
void HardFault_Handler(void)
{
    GPIOB->BCR = (1u << PIN_HEATER) | (1u << PIN_Q3);
    TIM1->CH1CVR = 0;
    TIM1->BDTR = 0;                                         /* MOE off */
    NVIC_SystemReset();
    for (;;) {}
}
