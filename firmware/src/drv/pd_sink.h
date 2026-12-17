#ifndef PD_SINK_H
#define PD_SINK_H
#include <stdint.h>
#include <stdbool.h>

/* USB PD 2.0/3.0 sink policy + protocol on top of bsp/pd_phy.h (v2 §2.4). Fixed-supply PDOs only (no PPS, no EPR).
 * The board is powered from VBUS alone, so this sink never sends a Hard Reset (that would switch our own supply off): when the
 * source misbehaves it sends a Soft Reset, and without Source_Capabilities it stays at the 5 V default (NO_PD).
 * The heater supply ceiling PD_MAX_MV is enforced here as well: no PDO above it is ever requested. */
#define PD_MAX_PDO 7

typedef enum { PDS_DETACHED = 0, PDS_WAIT_CAPS, PDS_WAIT_ACCEPT, PDS_WAIT_PS_RDY, PDS_READY, PDS_NO_PD } pd_sink_state_t;

typedef struct { uint16_t mv, ma; } pd_pdo_t;      /* fixed supply; mv = 0 for the other PDO types */

typedef struct {
    pd_sink_state_t state;
    uint8_t  cc;                 /* 1 or 2 once attached */
    uint8_t  n_pdo;
    pd_pdo_t pdo[PD_MAX_PDO];    /* last Source_Capabilities */
    uint8_t  src_rev;            /* spec revision of the source: 1 = 2.0, 2 = 3.0 */
    bool     contract;           /* an explicit contract is in place (PS_RDY received) and not being changed */
    uint16_t contract_mv, contract_ma;
    uint8_t  contract_pos;       /* 1-based object position, 0 = none */
    uint32_t contract_seq;       /* incremented at every new contract */
    uint16_t max_mv;             /* policy: highest voltage wanted */
    uint16_t caps_rx, requests, rejects, waits, soft_resets, hard_resets_rx, tx_fail;
} pd_sink_status_t;

void pd_sink_init(void);
void pd_sink_set_max_mv(uint16_t mv);           /* clamped to PD_MAX_MV; triggers a new request if another PDO fits better */
void pd_sink_step(uint32_t now_ms);             /* call every millisecond from the main loop (responses are due within ~24 ms) */
const pd_sink_status_t *pd_sink_status(void);
const char *pd_sink_state_str(pd_sink_state_t s);

/* pure helpers (tests) */
uint8_t pd_parse_caps(const uint8_t *msg, uint8_t len, pd_pdo_t *out);              /* returns the number of PDOs */
uint8_t pd_select_pdo(const pd_pdo_t *pdo, uint8_t n, uint16_t max_mv);              /* best fixed PDO position (1-based, >= 1) */
uint32_t pd_build_rdo(uint8_t pos, uint16_t ma);
uint16_t pd_header(uint8_t type, uint8_t ndo, uint8_t msg_id, uint8_t rev);

/* message types (USB PD 3.0 tables 6-5 / 6-6) */
enum { PD_CTRL_GOODCRC = 0x01, PD_CTRL_ACCEPT = 0x03, PD_CTRL_REJECT = 0x04, PD_CTRL_PING = 0x05, PD_CTRL_PS_RDY = 0x06,
       PD_CTRL_GET_SRC_CAP = 0x07, PD_CTRL_GET_SNK_CAP = 0x08, PD_CTRL_DR_SWAP = 0x09, PD_CTRL_PR_SWAP = 0x0A,
       PD_CTRL_VCONN_SWAP = 0x0B, PD_CTRL_WAIT = 0x0C, PD_CTRL_SOFT_RESET = 0x0D, PD_CTRL_NOT_SUPPORTED = 0x10 };
enum { PD_DATA_SRC_CAP = 0x01, PD_DATA_REQUEST = 0x02, PD_DATA_SNK_CAP = 0x04, PD_DATA_VDM = 0x0F };
#endif
