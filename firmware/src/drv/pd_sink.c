#include "pd_sink.h"
#include "../bsp/pd_phy.h"
#include "../config.h"
#include "../lib/fixed.h"
#include "../svc/log.h"
#include <string.h>

#define ATTACH_POLL_MS      10u
#define ATTACH_DEBOUNCE      5u      /* consecutive polls with the same CC */
#define CAPS_TIMEOUT_MS   3000u      /* no Source_Capabilities: plain 5 V source (or a PD source we missed) */
#define SENDER_RESPONSE_MS  30u      /* tSenderResponse (24..30 ms) */
#define PS_TRANSITION_MS   600u      /* tPSTransition (450..550 ms) + margin */
#define WAIT_RETRY_MS      100u      /* tSinkRequest after a Wait */
#define REQUEST_MA        3000u      /* never ask for more than this (cable without e-marker: 3 A) */

static pd_sink_status_t g;
static uint32_t g_t0, g_poll_at;
static uint8_t g_det_cc, g_det_n;
static uint8_t g_msg_id;             /* MessageIDCounter (3 bits) */
static uint8_t g_last_rx_id;         /* 0xFF: none */
static uint8_t g_req_pos;            /* position of the request in flight */
static uint16_t g_req_mv, g_req_ma;
static bool g_retry_pending;         /* a Wait was received: request again at g_t0 + WAIT_RETRY_MS */
static uint8_t g_rejected_pos;       /* do not request this position again until the caps or the policy change */

const char *pd_sink_state_str(pd_sink_state_t s)
{
    static const char *const N[] = { "DETACHED", "WAIT_CAPS", "WAIT_ACCEPT", "WAIT_PS_RDY", "READY", "NO_PD" };
    return N[(unsigned)s <= PDS_NO_PD ? s : 0];
}

/* ---- pure helpers --------------------------------------------------------------------------- */
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

uint16_t pd_header(uint8_t type, uint8_t ndo, uint8_t msg_id, uint8_t rev)
{
    /* bit 15 extended = 0, 14..12 data objects, 11..9 message id, 8 power role (0 = sink), 7..6 revision, 5 data role (0 = UFP) */
    return (uint16_t)((type & 0x1Fu) | ((uint32_t)(rev & 3u) << 6) | ((uint32_t)(msg_id & 7u) << 9) | ((uint32_t)(ndo & 7u) << 12));
}

uint8_t pd_parse_caps(const uint8_t *msg, uint8_t len, pd_pdo_t *out)
{
    if (len < 2) return 0;
    const uint16_t h = (uint16_t)(msg[0] | (msg[1] << 8));
    uint8_t n = (uint8_t)((h >> 12) & 7u);
    if (len < 2u + 4u * n) n = (uint8_t)((len - 2u) / 4u);
    for (uint8_t i = 0; i < n; i++) {
        const uint32_t p = rd32(msg + 2 + 4 * i);
        if ((p >> 30) == 0u) {                                       /* fixed supply */
            out[i].mv = (uint16_t)(((p >> 10) & 0x3FFu) * 50u);
            out[i].ma = (uint16_t)((p & 0x3FFu) * 10u);
        } else {
            out[i].mv = 0; out[i].ma = 0;                            /* battery / variable / augmented: not used */
        }
    }
    return n;
}

uint8_t pd_select_pdo(const pd_pdo_t *pdo, uint8_t n, uint16_t max_mv)
{
    uint8_t best = 1;                                                /* PDO 1 is always vSafe5V */
    uint16_t best_mv = 0;
    for (uint8_t i = 0; i < n; i++) {
        if (pdo[i].mv == 0 || pdo[i].mv > max_mv || pdo[i].mv > PD_MAX_MV) continue;
        if (pdo[i].mv > best_mv) { best_mv = pdo[i].mv; best = (uint8_t)(i + 1u); }
    }
    return best;
}

uint32_t pd_build_rdo(uint8_t pos, uint16_t ma)
{
    const uint32_t c = (uint32_t)(ma / 10u) & 0x3FFu;
    /* bits 31..28 position, 24 no USB suspend, 19..10 operating current, 9..0 maximum operating current */
    return ((uint32_t)(pos & 0x0Fu) << 28) | (1u << 24) | (c << 10) | c;
}

/* ---- protocol -------------------------------------------------------------------------------- */
static uint8_t rev(void) { return g.src_rev >= 2u ? 2u : 1u; }

static bool send(uint8_t type, const uint32_t *obj, uint8_t ndo)
{
    uint8_t b[PD_MSG_MAX];
    const uint16_t h = pd_header(type, ndo, g_msg_id, rev());
    b[0] = (uint8_t)h; b[1] = (uint8_t)(h >> 8);
    for (uint8_t i = 0; i < ndo; i++) wr32(b + 2 + 4 * i, obj[i]);
    const bool ok = pd_phy_tx(b, (uint8_t)(2u + 4u * ndo));
    g_msg_id = (uint8_t)((g_msg_id + 1u) & 7u);                      /* incremented on GoodCRC and on a final failure */
    if (!ok && g.tx_fail != 0xFFFFu) g.tx_fail++;
    return ok;
}

static void lose_contract(void)
{
    g.contract = false;
}

static void go_wait_caps(uint32_t now)
{
    lose_contract();
    g.state = PDS_WAIT_CAPS;
    g_t0 = now;
    g_retry_pending = false;
}

static void soft_reset(uint32_t now)
{
    g_msg_id = 0;
    g_last_rx_id = 0xFF;
    if (g.soft_resets != 0xFFFFu) g.soft_resets++;
    (void)send(PD_CTRL_SOFT_RESET, NULL, 0);                         /* the source answers Accept and sends its caps again */
    go_wait_caps(now);
    LOGW("pd", "soft reset");
}

static void request(uint32_t now)
{
    const uint8_t pos = pd_select_pdo(g.pdo, g.n_pdo, g.max_mv);
    const pd_pdo_t *p = &g.pdo[pos - 1u];
    uint16_t ma = p->ma < REQUEST_MA ? p->ma : REQUEST_MA;
    if (ma == 0) ma = 100;
    const uint32_t rdo = pd_build_rdo(pos, ma);
    g_req_pos = pos; g_req_mv = p->mv ? p->mv : 5000; g_req_ma = ma;
    g_retry_pending = false;
    if (g.requests != 0xFFFFu) g.requests++;
    g.contract = false;                                              /* the voltage may move from here on */
    if (send(PD_DATA_REQUEST, &rdo, 1)) {
        g.state = PDS_WAIT_ACCEPT;
        g_t0 = now;
        LOGI("pd", "request PDO %u: %u mV %u mA", (unsigned)pos, (unsigned)g_req_mv, (unsigned)ma);
    } else {
        soft_reset(now);
    }
}

static void send_sink_caps(void)
{
    uint32_t o[3];
    uint8_t n = 0;
    o[n++] = (1u << 28) | ((5000u / 50u) << 10) | (100u / 10u);     /* 5 V 100 mA, "higher capability": needs more than vSafe5V */
    if (PD_MAX_MV >= 9000) o[n++] = ((9000u / 50u) << 10) | (3000u / 10u);
    if (PD_MAX_MV >= 12000) o[n++] = ((12000u / 50u) << 10) | (3000u / 10u);
    (void)send(PD_DATA_SNK_CAP, o, n);
}

static void not_supported(void)
{
    if (rev() >= 2u) (void)send(PD_CTRL_NOT_SUPPORTED, NULL, 0);
    else (void)send(PD_CTRL_REJECT, NULL, 0);
}

static void on_message(const pd_msg_t *m, uint32_t now)
{
    if (m->len < 2) return;
    const uint16_t h = (uint16_t)(m->data[0] | (m->data[1] << 8));
    const uint8_t type = (uint8_t)(h & 0x1Fu), ndo = (uint8_t)((h >> 12) & 7u), id = (uint8_t)((h >> 9) & 7u);
    const bool ext = (h & 0x8000u) != 0;

    if (ndo == 0 && !ext && type == PD_CTRL_SOFT_RESET) {            /* resets the counters, answered with Accept */
        g_msg_id = 0;
        g_last_rx_id = id;
        (void)send(PD_CTRL_ACCEPT, NULL, 0);
        if (g.soft_resets != 0xFFFFu) g.soft_resets++;
        go_wait_caps(now);
        return;
    }
    if (id == g_last_rx_id && !(ndo > 0 && type == PD_DATA_SRC_CAP)) return;   /* a retransmission (our GoodCRC was lost) */
    g_last_rx_id = id;

    if (ext) { not_supported(); return; }
    if (ndo == 0) {
        switch (type) {
        case PD_CTRL_ACCEPT:
            if (g.state == PDS_WAIT_ACCEPT) { g.state = PDS_WAIT_PS_RDY; g_t0 = now; }
            break;
        case PD_CTRL_REJECT:
        case PD_CTRL_WAIT:
            if (g.state == PDS_WAIT_ACCEPT) {
                if (type == PD_CTRL_REJECT) { if (g.rejects != 0xFFFFu) g.rejects++; g_rejected_pos = g_req_pos; }
                else { if (g.waits != 0xFFFFu) g.waits++; g_retry_pending = true; }
                g_t0 = now;
                /* the previous contract (if any) stays valid */
                if (g.contract_pos != 0) { g.state = PDS_READY; g.contract = true; }
                else g.state = PDS_WAIT_CAPS;
                LOGW("pd", "request %s", type == PD_CTRL_REJECT ? "rejected" : "answered with Wait");
            }
            break;
        case PD_CTRL_PS_RDY:
            if (g.state == PDS_WAIT_PS_RDY) {
                g.state = PDS_READY;
                g.contract = true;
                g.contract_pos = g_req_pos; g.contract_mv = g_req_mv; g.contract_ma = g_req_ma;
                g.contract_seq++;
                g_rejected_pos = 0;
                LOGI("pd", "contract %u mV %u mA", (unsigned)g.contract_mv, (unsigned)g.contract_ma);
            }
            break;
        case PD_CTRL_GET_SNK_CAP:
            send_sink_caps();
            break;
        case PD_CTRL_PING:
        case PD_CTRL_GOODCRC:
            break;
        case PD_CTRL_DR_SWAP: case PD_CTRL_PR_SWAP: case PD_CTRL_VCONN_SWAP:
            (void)send(PD_CTRL_REJECT, NULL, 0);
            break;
        default:
            not_supported();
            break;
        }
        return;
    }
    switch (type) {
    case PD_DATA_SRC_CAP: {
        if (g.caps_rx != 0xFFFFu) g.caps_rx++;
        g.src_rev = (uint8_t)((h >> 6) & 3u);
        g.n_pdo = pd_parse_caps(m->data, m->len, g.pdo);
        if (g.n_pdo == 0) break;
        g_rejected_pos = 0;
        request(now);
        break;
    }
    case PD_DATA_VDM:
        if (rev() >= 2u && m->len >= 6 && (m->data[3] & 0x80u)) not_supported();   /* structured VDM: not supported */
        break;                                                                     /* unstructured / PD 2.0: ignored */
    default:
        not_supported();
        break;
    }
}

void pd_sink_init(void)
{
    memset(&g, 0, sizeof g);
    g.max_mv = 5000;
    g_t0 = g_poll_at = 0;
    g_det_cc = g_det_n = 0;
    g_msg_id = 0;
    g_last_rx_id = 0xFF;
    g_retry_pending = false;
    g_rejected_pos = 0;
    pd_phy_init();
}

void pd_sink_set_max_mv(uint16_t mv)
{
    if (mv > PD_MAX_MV) mv = PD_MAX_MV;
    if (mv < 5000) mv = 5000;
    if (mv != g.max_mv) g_rejected_pos = 0;
    g.max_mv = mv;
}

const pd_sink_status_t *pd_sink_status(void) { return &g; }

void pd_sink_step(uint32_t now)
{
    if (g.state != PDS_DETACHED && pd_phy_take_hard_reset()) {
        /* the source resets VBUS to 0 V and back to 5 V; we most likely lose power on the way */
        if (g.hard_resets_rx != 0xFFFFu) g.hard_resets_rx++;
        g_msg_id = 0; g_last_rx_id = 0xFF;
        g.contract_pos = 0; g.contract_mv = 5000; g.contract_ma = 0;
        go_wait_caps(now);
        LOGW("pd", "hard reset received");
    }

    if (g.state == PDS_DETACHED) {
        if (!time_reached(now, g_poll_at)) return;
        g_poll_at = now + ATTACH_POLL_MS;
        const uint8_t cc = pd_phy_cc_detect();
        if (cc == 0 || cc != g_det_cc) { g_det_cc = cc; g_det_n = cc ? 1u : 0u; return; }
        if (++g_det_n < ATTACH_DEBOUNCE) return;
        g.cc = cc;
        pd_phy_select(cc);
        go_wait_caps(now);
        LOGI("pd", "source attached on CC%u", (unsigned)cc);
        return;
    }

    pd_msg_t m;
    for (int i = 0; i < 4 && pd_phy_rx(&m); i++) on_message(&m, now);

    switch (g.state) {
    case PDS_WAIT_CAPS:
        if (g_retry_pending && g.n_pdo && (now - g_t0) >= WAIT_RETRY_MS) request(now);
        else if ((now - g_t0) >= CAPS_TIMEOUT_MS) { g.state = PDS_NO_PD; LOGW("pd", "no source capabilities: 5 V only"); }
        break;
    case PDS_WAIT_ACCEPT:
        if ((now - g_t0) > SENDER_RESPONSE_MS) soft_reset(now);
        break;
    case PDS_WAIT_PS_RDY:
        if ((now - g_t0) > PS_TRANSITION_MS) soft_reset(now);
        break;
    case PDS_READY:
        if (g_retry_pending && (now - g_t0) >= WAIT_RETRY_MS) { request(now); break; }
        if (g.n_pdo) {
            const uint8_t want = pd_select_pdo(g.pdo, g.n_pdo, g.max_mv);
            if (want != g.contract_pos && want != g_rejected_pos) request(now);   /* the policy changed */
        }
        break;
    default:
        break;
    }
}
