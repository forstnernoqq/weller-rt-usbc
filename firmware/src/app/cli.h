#ifndef CLI_H
#define CLI_H
#include <stdint.h>
#include <stdbool.h>

/* UART console for bring-up and service (§4.10). */
void cli_init(void);
void cli_poll(uint32_t now_ms);                 /* every 10 ms */
void cli_exec(const char *line, uint32_t now_ms);   /* also used by the tests and the simulator */
bool cli_display_hold(uint32_t now_ms);         /* a test pattern owns the display */
#endif
