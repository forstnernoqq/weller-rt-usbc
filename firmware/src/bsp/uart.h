#ifndef BSP_UART_H
#define BSP_UART_H
#include <stdint.h>
#include <stddef.h>

void uart_init(uint32_t baud);
size_t uart_write(const void *data, size_t len);   /* non-blocking; returns the bytes accepted */
int uart_getc(void);                               /* -1 if nothing received */
int uart_tx_idle(void);
#endif
