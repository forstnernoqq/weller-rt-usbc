#ifndef APP_H
#define APP_H
#include <stdint.h>
#include <stdbool.h>

/* Application glue shared by the firmware and the host simulator. */
void app_init(void);              /* after clock_init() and gpio_init_safe() */
void app_run(void);               /* one scheduler pass; the caller sleeps afterwards */
void app_systick_1ms(void);       /* from the SysTick interrupt */
struct ui_s;
const struct ui_s *app_ui_ptr(void);
extern bool app_store_flash;
extern bool app_display_enabled;
#endif
