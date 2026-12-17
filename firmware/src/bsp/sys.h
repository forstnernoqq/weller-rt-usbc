#ifndef BSP_SYS_H
#define BSP_SYS_H
#include <stdint.h>
#include <stdbool.h>

typedef enum { RST_POWER = 0, RST_PIN, RST_IWDG, RST_SOFT, RST_BOR, RST_OTHER } reset_cause_t;

reset_cause_t sys_reset_cause(void);        /* reads and clears the flags */
const char *sys_reset_cause_str(reset_cause_t c);
void sys_reset(void);
void wdg_init(void);                        /* IWDG ~500 ms */
void wdg_feed(void);
void sys_uid(uint8_t out[12]);
void sys_wfi(void);
/* USB update mode: heater off, Q3 off, then a software reset into the ROM bootloader (USB ISP on PC16/PC17, use wchisp).
 * Does not return on the target. The bootloader-entry bit is cleared again at every normal start (sys_boot_mode_clear). */
void sys_enter_bootloader(void);
void sys_boot_mode_clear(void);
#endif
