#include "pd_phy.h"
#include "board.h"
#include "clock.h"
#include "irq.h"
#include "ch32x035_usbpd.h"
#include <string.h>

/* USB PD PHY of the CH32X035, register sequence from WCH's EVT example USBPD_SNK (PD_Process.c, V1.0.1):
 *  - receive: DMA into g_rx, IE_RX_ACT; a SOP0 message (not a GoodCRC) is copied to a small queue and answered with GoodCRC
 *    30 us later from the interrupt (non-blocking transmit, IE_TX_END re-arms the receiver);
 *  - transmit (main loop): blocking, then up to ~750 us for the GoodCRC, 3 tries.
 * Differences to the example: CC_PD (the internal pull-down) is not enabled because the board has external 5.1k Rd (R6/R7) and both
 * together would halve Rd [verify at bring-up: if no source attaches, try PD_INTERNAL_RD=1 with R6/R7 removed]; the GoodCRC carries the
 * revision of the received message instead of a fixed 2.0. */
#ifndef PD_INTERNAL_RD
#define PD_INTERNAL_RD 0
#endif
#define CC_RD (PD_INTERNAL_RD ? CC_PD : 0u)
#define RXQ 4

static __attribute__((aligned(4))) uint8_t g_rx[34];
static __attribute__((aligned(4))) uint8_t g_tx[34];
static __attribute__((aligned(4))) uint8_t g_ack[2];
static pd_msg_t g_q[RXQ];
static volatile uint8_t g_qh, g_qt;
static volatile bool g_hard_reset, g_ack_busy;
static uint8_t g_cc;

static void rx_mode(void)
{
    USBPD->CONFIG |= PD_ALL_CLR;
    USBPD->CONFIG &= (uint16_t)~PD_ALL_CLR;
    USBPD->CONFIG |= IE_RX_ACT | IE_RX_RESET | PD_DMA_EN;
    USBPD->DMA = (uint16_t)(uint32_t)g_rx;
    USBPD->CONTROL &= (uint8_t)~PD_TX_EN;
    USBPD->BMC_CLK_CNT = UPD_TMR_RX_48M;
    USBPD->CONTROL |= BMC_START;
}

static void cc_lve(bool on)
{
    volatile uint16_t *p = (USBPD->CONFIG & CC_SEL) ? &USBPD->PORT_CC2 : &USBPD->PORT_CC1;
    if (on) *p |= CC_LVE; else *p &= (uint16_t)~CC_LVE;
}

static void send_pack(const uint8_t *buf, uint8_t len, uint8_t sop)
{
    cc_lve(true);
    USBPD->BMC_CLK_CNT = UPD_TMR_TX_48M;
    USBPD->DMA = (uint16_t)(uint32_t)buf;
    USBPD->TX_SEL = sop;
    USBPD->BMC_TX_SZ = len;
    USBPD->CONTROL |= PD_TX_EN;
    USBPD->STATUS &= BMC_AUX_INVALID;
    USBPD->CONTROL |= BMC_START;
}

void pd_phy_init(void)
{
    RCC->APB2PCENR |= RCC_IOPCEN | RCC_AFIOEN;
    RCC->AHBPCENR |= RCC_USBPD;
    AFIO->CTLR |= USBPD_IN_HVT | USBPD_PHY_V33;            /* VDD = 3.3 V: the PHY uses VDD directly */
    USBPD->CONFIG = PD_DMA_EN;
    USBPD->STATUS = BUF_ERR | IF_RX_BIT | IF_RX_BYTE | IF_RX_ACT | IF_RX_RESET | IF_TX_END;
    USBPD->PORT_CC1 = CC_CMP_66 | CC_RD;
    USBPD->PORT_CC2 = CC_CMP_66 | CC_RD;
    g_qh = g_qt = 0;
    g_hard_reset = g_ack_busy = false;
    g_cc = 0;
    NVIC_SetPriority(USBPD_IRQn, 0x00);                    /* group 0: GoodCRC is due within tTransmit (195 us) */
}

uint8_t pd_phy_cc_detect(void)
{
    bool c1, c2;
    USBPD->PORT_CC1 = (uint16_t)((USBPD->PORT_CC1 & ~(CC_CMP_Mask | PA_CC_AI)) | CC_CMP_22);
    delay_us(2);
    c1 = (USBPD->PORT_CC1 & PA_CC_AI) != 0;
    USBPD->PORT_CC2 = (uint16_t)((USBPD->PORT_CC2 & ~(CC_CMP_Mask | PA_CC_AI)) | CC_CMP_22);
    delay_us(2);
    c2 = (USBPD->PORT_CC2 & PA_CC_AI) != 0;
    USBPD->PORT_CC1 = (uint16_t)((USBPD->PORT_CC1 & ~CC_CMP_Mask) | CC_CMP_66);
    USBPD->PORT_CC2 = (uint16_t)((USBPD->PORT_CC2 & ~CC_CMP_Mask) | CC_CMP_66);
    if (c1) return 1;                                      /* both: an A-to-C cable with pull-ups on both lines -> CC1 */
    if (c2) return 2;
    return 0;
}

void pd_phy_select(uint8_t cc)
{
    g_cc = cc;
    if (cc == 0) { NVIC_DisableIRQ(USBPD_IRQn); return; }
    if (cc == 2) USBPD->CONFIG |= CC_SEL; else USBPD->CONFIG &= (uint16_t)~CC_SEL;
    rx_mode();
    NVIC_EnableIRQ(USBPD_IRQn);
}

bool pd_phy_rx(pd_msg_t *m)
{
    if (g_qt == g_qh) return false;
    *m = g_q[g_qt];
    g_qt = (uint8_t)((g_qt + 1u) % RXQ);
    return true;
}

bool pd_phy_take_hard_reset(void)
{
    const bool r = g_hard_reset;
    g_hard_reset = false;
    return r;
}

bool pd_phy_tx(const uint8_t *msg, uint8_t len)
{
    if (g_cc == 0 || len < 2 || len > PD_MSG_MAX) return false;
    const uint8_t id = (uint8_t)((msg[1] >> 1) & 7u);
    for (uint32_t t = 0; g_ack_busy && t < 2000u; t++) delay_us(1);   /* a GoodCRC of the interrupt is still going out */
    memcpy(g_tx, msg, len);
    bool ok = false;
    NVIC_DisableIRQ(USBPD_IRQn);
    for (int attempt = 0; attempt < 3 && !ok; attempt++) {
        send_pack(g_tx, len, UPD_SOP0);
        uint32_t t = 0;
        while (!(USBPD->STATUS & IF_TX_END) && t < 2000u) { delay_us(1); t++; }   /* < 1.2 ms for 30 bytes at 300 kbit/s */
        USBPD->STATUS = IF_TX_END;
        cc_lve(false);
        /* receive the GoodCRC */
        USBPD->CONFIG |= PD_ALL_CLR;
        USBPD->CONFIG &= (uint16_t)~PD_ALL_CLR;
        USBPD->CONTROL &= (uint8_t)~PD_TX_EN;
        USBPD->DMA = (uint16_t)(uint32_t)g_rx;
        USBPD->BMC_CLK_CNT = UPD_TMR_RX_48M;
        USBPD->CONTROL |= BMC_START;
        for (uint32_t w = 0; w < 250u; w++) {
            if (USBPD->STATUS & IF_RX_ACT) {
                const uint8_t aux = USBPD->STATUS & MASK_PD_STAT;
                USBPD->STATUS = IF_RX_ACT;
                if (aux == PD_RX_SOP0 && USBPD->BMC_BYTE_CNT == 6 && (g_rx[0] & 0x1Fu) == DEF_TYPE_GOODCRC &&
                    ((g_rx[1] >> 1) & 7u) == id) { ok = true; break; }
                rx_mode();                                          /* something else: keep listening */
            }
            delay_us(3);
        }
    }
    rx_mode();
    USBPD->STATUS = IF_RX_ACT | IF_TX_END;
    NVIC_EnableIRQ(USBPD_IRQn);
    return ok;
}

void USBPD_IRQHandler(void) __attribute__((interrupt));
void USBPD_IRQHandler(void)
{
    const uint8_t st = USBPD->STATUS;
    if (st & IF_RX_ACT) {
        USBPD->STATUS = IF_RX_ACT;
        const uint16_t n = USBPD->BMC_BYTE_CNT;
        if ((st & MASK_PD_STAT) == PD_RX_SOP0 && n >= 6u) {
            const bool goodcrc = n == 6u && (g_rx[0] & 0x1Fu) == DEF_TYPE_GOODCRC && !(g_rx[1] & 0x70u);
            if (!goodcrc) {
                const uint8_t len = (uint8_t)((n - 4u) > PD_MSG_MAX ? PD_MSG_MAX : (n - 4u));   /* without the CRC */
                const uint8_t next = (uint8_t)((g_qh + 1u) % RXQ);
                if (next != g_qt) { g_q[g_qh].len = len; memcpy(g_q[g_qh].data, g_rx, len); g_qh = next; }
                const uint8_t rev = (uint8_t)((g_rx[0] >> 6) & 3u);
                delay_us(30);
                g_ack[0] = (uint8_t)(DEF_TYPE_GOODCRC | ((rev >= 2u ? 2u : 1u) << 6));   /* sink, UFP */
                g_ack[1] = (uint8_t)(g_rx[1] & 0x0Eu);                                  /* the message id of the received message */
                g_ack_busy = true;
                USBPD->CONFIG |= IE_TX_END;
                send_pack(g_ack, 2, UPD_SOP0);
                return;
            }
        }
        rx_mode();                                         /* nothing to answer: keep receiving */
    }
    if (st & IF_TX_END) {                                  /* our GoodCRC is out */
        USBPD->STATUS = IF_TX_END;
        cc_lve(false);
        USBPD->CONFIG &= (uint16_t)~IE_TX_END;
        g_ack_busy = false;
        rx_mode();
    }
    if (st & IF_RX_RESET) {
        USBPD->STATUS = IF_RX_RESET;
        g_hard_reset = true;
        rx_mode();
    }
}
