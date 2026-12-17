#include "uart.h"
#include "board.h"
#include "ch32x035_usart.h"

/* USART1 on PB10 (TX) / PB11 (RX), 8N1, interrupt driven ring buffers. */
#define TX_SIZE 1024u
#define RX_SIZE 128u
#define ST_RXNE 0x0020u
#define ST_TXE  0x0080u
#define ST_TC   0x0040u
#define CR_RXNEIE 0x0020u
#define CR_TXEIE  0x0080u

static uint8_t g_tx[TX_SIZE], g_rx[RX_SIZE];
static volatile uint16_t g_tx_h, g_tx_t, g_rx_h, g_rx_t;

void uart_init(uint32_t baud)
{
    RCC->APB2PCENR |= RCC_USART1EN;
    USART_InitTypeDef u;
    USART_StructInit(&u);
    u.USART_BaudRate = baud;
    u.USART_WordLength = USART_WordLength_8b;
    u.USART_StopBits = USART_StopBits_1;
    u.USART_Parity = USART_Parity_No;
    u.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    u.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &u);
    USART1->CTLR1 |= CR_RXNEIE;
    USART_Cmd(USART1, ENABLE);
    g_tx_h = g_tx_t = g_rx_h = g_rx_t = 0;
    NVIC_SetPriority(USART1_IRQn, 0xC0);
    NVIC_EnableIRQ(USART1_IRQn);
}

size_t uart_write(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t n = 0;
    while (n < len) {
        const uint16_t next = (uint16_t)((g_tx_h + 1u) % TX_SIZE);
        if (next == g_tx_t) break;                          /* full: the caller decides (log lines are dropped, the console waits) */
        g_tx[g_tx_h] = p[n++];
        g_tx_h = next;
    }
    if (n) USART1->CTLR1 |= CR_TXEIE;
    return n;
}

int uart_getc(void)
{
    if (g_rx_t == g_rx_h) return -1;
    const int c = g_rx[g_rx_t];
    g_rx_t = (uint16_t)((g_rx_t + 1u) % RX_SIZE);
    return c;
}

int uart_tx_idle(void) { return g_tx_h == g_tx_t && (USART1->STATR & ST_TC); }

void USART1_IRQHandler(void) __attribute__((interrupt));
void USART1_IRQHandler(void)
{
    const uint16_t st = USART1->STATR;
    if (st & ST_RXNE) {
        const uint8_t c = (uint8_t)USART1->DATAR;
        const uint16_t next = (uint16_t)((g_rx_h + 1u) % RX_SIZE);
        if (next != g_rx_t) { g_rx[g_rx_h] = c; g_rx_h = next; }
    }
    if ((st & ST_TXE) && (USART1->CTLR1 & CR_TXEIE)) {
        if (g_tx_t != g_tx_h) { USART1->DATAR = g_tx[g_tx_t]; g_tx_t = (uint16_t)((g_tx_t + 1u) % TX_SIZE); }
        else USART1->CTLR1 &= (uint16_t)~CR_TXEIE;
    }
}
