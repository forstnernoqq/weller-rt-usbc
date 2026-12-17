#ifndef BSP_PD_PHY_H
#define BSP_PD_PHY_H
#include <stdint.h>
#include <stdbool.h>

/* USB PD physical layer of the CH32X035 (BMC on CC1 = PC14 / CC2 = PC15). External 5.1k Rd (R6/R7) make the board a sink.
 * Received SOP messages are answered with GoodCRC in the interrupt and queued; the protocol lives in drv/pd_sink.c. */
#define PD_MSG_MAX 30                         /* 2-byte header + 7 data objects (CRC handled by the hardware) */

typedef struct { uint8_t len; uint8_t data[PD_MSG_MAX]; } pd_msg_t;

void pd_phy_init(void);                       /* sink, receiver off until pd_phy_select() */
uint8_t pd_phy_cc_detect(void);               /* 0: no source, 1: Rp on CC1, 2: Rp on CC2 */
void pd_phy_select(uint8_t cc);               /* 1/2: start receiving on that CC; 0: receiver off */
bool pd_phy_rx(pd_msg_t *m);                  /* next received message (not GoodCRC), false if none */
bool pd_phy_tx(const uint8_t *msg, uint8_t len);   /* send; true once the matching GoodCRC arrived (3 tries, <= ~3 ms, blocking) */
bool pd_phy_take_hard_reset(void);            /* a Hard Reset was received since the last call */
#endif
