/* WRT v2 firmware entry point (CH32X035G8U6). The startup code (third_party/wch_ch32x035/startup) runs SystemInit (48 MHz HSI). */
#include "app/app.h"
#include "bsp/clock.h"
#include "bsp/gpio.h"
#include "bsp/sys.h"

void systick_hook_1ms(void) { app_systick_1ms(); }

int main(void)
{
    gpio_init_safe();          /* PB9 (heater) low and Q3 off first, everything else in its safe state */
    clock_init();
    app_init();
    for (;;) {
        app_run();
        /* No sys_wfi() here: with the core asleep the ADC/DMA burst stops after a few conversions, the control loop stalls (E08) and
         * the IWDG resets the board every 1-2 s (hardware, 2026-12-17: 0 of 5 resets OK with it, 5 of 5 without; the first run right
         * after flashing can look fine). */
    }
}
