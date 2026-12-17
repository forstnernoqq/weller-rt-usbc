#include "flash_store.h"
#include "../bsp/flash.h"
#include "../bsp/clock.h"
#include "../lib/crc16.h"
#include "../lib/fixed.h"
#include <string.h>

#define MAGIC   0x53545257u          /* 'WRTS' */
#define COMMIT  0xC0DEC0DEu
#define WRITE_DELAY_MS   300u
#define RETRY_DELAY_MS  2000u
#define A_IMG   240u                 /* image bytes in page A */
#define B_COMMIT 248u                /* the commit pair is the last double word of page B: programmed last */

enum { ST_IDLE = 0, ST_ERASE_A, ST_ERASE_B, ST_PROG_A, ST_PROG_B, ST_VERIFY };

static uint8_t g_img[FSTORE_IMAGE];
static uint8_t g_pg[FLASH_PAGE_SIZE];
static fstore_stats_t g_st;
static uint32_t g_last_change_ms, g_retry_at_ms;
static uint8_t g_wslot;              /* slot being written */
static uint32_t g_wseq;
static uint16_t g_wcrc;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t page_a(uint8_t slot) { return FLASH_STORE_BASE + (uint32_t)slot * 2u * FLASH_PAGE_SIZE; }
static uint32_t page_b(uint8_t slot) { return page_a(slot) + FLASH_PAGE_SIZE; }

/* true if the slot holds a complete record; *seq receives its sequence number */
static bool slot_valid(uint8_t slot, uint32_t *seq)
{
    const uint8_t *a = flash_ptr(page_a(slot)), *b = flash_ptr(page_b(slot));
    if (rd32(a) != MAGIC || rd16(a + 8) != FSTORE_IMAGE) return false;
    if (rd32(b + B_COMMIT) != COMMIT || rd32(b + B_COMMIT + 4u) != ~COMMIT) return false;
    if (rd32(a + 4) != rd32(b + 16)) return false;
    const uint16_t crc = rd16(a + 10);
    if (rd16(b + 20) != crc) return false;
    uint8_t img[FSTORE_IMAGE];
    memcpy(img, a + 16, A_IMG);
    memcpy(img + A_IMG, b, FSTORE_IMAGE - A_IMG);
    if (crc16_ccitt(img, FSTORE_IMAGE) != crc) return false;
    *seq = rd32(a + 4);
    return true;
}

void flash_store_init(void)
{
    memset(g_img, 0xFF, sizeof g_img);
    memset(&g_st, 0, sizeof g_st);
    g_st.last_ok = true;
    g_retry_at_ms = 0;
    uint32_t best = 0; int bs = -1;
    for (uint8_t s = 0; s < FSTORE_SLOTS; s++) {
        uint32_t q;
        if (slot_valid(s, &q) && (bs < 0 || (int32_t)(q - best) > 0)) { best = q; bs = s; }
    }
    if (bs >= 0) {
        memcpy(g_img, flash_ptr(page_a((uint8_t)bs)) + 16, A_IMG);
        memcpy(g_img + A_IMG, flash_ptr(page_b((uint8_t)bs)), FSTORE_IMAGE - A_IMG);
        g_st.seq = best; g_st.slot = (uint8_t)bs;
    } else {
        g_st.blank = true;
        g_st.slot = FSTORE_SLOTS - 1u;                        /* the first record goes to slot 0 */
    }
}

static bool ops_read(uint16_t off, uint8_t *dst, uint16_t len)
{
    if ((uint32_t)off + len > FSTORE_IMAGE) return false;
    memcpy(dst, g_img + off, len);
    return true;
}

static bool ops_write(uint16_t off, const uint8_t *src, uint8_t len)
{
    if ((uint32_t)off + len > FSTORE_IMAGE) return false;
    if (memcmp(g_img + off, src, len) != 0) {
        memcpy(g_img + off, src, len);
        g_st.dirty = true;
        g_last_change_ms = millis();
    }
    return true;
}

static bool ops_busy(void) { return false; }
static bool ops_last_ok(void) { return g_st.last_ok; }
static const store_ops_t OPS = { ops_read, ops_write, ops_busy, ops_last_ok };
const store_ops_t *flash_store_ops(void) { return &OPS; }
const fstore_stats_t *flash_store_stats(void) { return &g_st; }

static void fail(uint32_t now)
{
    g_st.last_ok = false;
    g_st.errors++;
    g_st.step = ST_IDLE;
    g_retry_at_ms = now + RETRY_DELAY_MS;
}

void flash_store_task(uint32_t now_ms, bool may_stall)
{
    if (g_st.step == ST_IDLE) {
        if (!g_st.dirty) return;
        if ((uint32_t)(now_ms - g_last_change_ms) < WRITE_DELAY_MS) return;
        if (g_retry_at_ms && !time_reached(now_ms, g_retry_at_ms)) return;
        g_retry_at_ms = 0;
        g_wslot = (uint8_t)((g_st.slot + 1u) % FSTORE_SLOTS);   /* never the slot of the newest record */
        g_wseq = g_st.seq + 1u;
        g_st.dirty = false;                                   /* a change from here on starts another write */
        g_wcrc = crc16_ccitt(g_img, FSTORE_IMAGE);
        g_st.step = ST_ERASE_A;
    }
    if (!may_stall) return;

    switch (g_st.step) {
    case ST_ERASE_A:
        if (!flash_erase_page(page_a(g_wslot))) { g_st.dirty = true; fail(now_ms); return; }
        g_st.erases++;
        g_st.step = ST_ERASE_B;
        break;
    case ST_ERASE_B:
        if (!flash_erase_page(page_b(g_wslot))) { g_st.dirty = true; fail(now_ms); return; }
        g_st.step = ST_PROG_A;
        break;
    case ST_PROG_A:
        /* the image may have changed since the write started: the CRC and both pages are built from the same snapshot */
        g_wcrc = crc16_ccitt(g_img, FSTORE_IMAGE);
        memset(g_pg, 0, sizeof g_pg);
        wr32(g_pg, MAGIC); wr32(g_pg + 4, g_wseq);
        g_pg[8] = (uint8_t)(FSTORE_IMAGE & 0xFFu); g_pg[9] = (uint8_t)(FSTORE_IMAGE >> 8);
        g_pg[10] = (uint8_t)g_wcrc; g_pg[11] = (uint8_t)(g_wcrc >> 8);
        memcpy(g_pg + 16, g_img, A_IMG);
        if (!flash_program_page(page_a(g_wslot), g_pg)) { g_st.dirty = true; fail(now_ms); return; }
        memset(g_pg, 0, sizeof g_pg);                          /* page B is built now: same snapshot as long as nothing changed */
        memcpy(g_pg, g_img + A_IMG, FSTORE_IMAGE - A_IMG);
        wr32(g_pg + 16, g_wseq);
        g_pg[20] = (uint8_t)g_wcrc; g_pg[21] = (uint8_t)(g_wcrc >> 8);
        wr32(g_pg + B_COMMIT, COMMIT); wr32(g_pg + B_COMMIT + 4u, ~COMMIT);
        g_st.step = ST_PROG_B;
        break;
    case ST_PROG_B: {
        /* a change between the two pages: restart (the CRC of page A covers the old snapshot) */
        if (crc16_ccitt(g_img, FSTORE_IMAGE) != g_wcrc) { g_st.dirty = true; g_st.step = ST_ERASE_A; return; }
        if (!flash_program_page(page_b(g_wslot), g_pg)) { g_st.dirty = true; fail(now_ms); return; }
        g_st.step = ST_VERIFY;
        break;
    }
    case ST_VERIFY: {
        uint32_t q;
        g_st.step = ST_IDLE;
        if (slot_valid(g_wslot, &q) && q == g_wseq) {
            g_st.seq = g_wseq; g_st.slot = g_wslot; g_st.commits++; g_st.last_ok = true; g_st.blank = false;
        } else {
            g_st.dirty = true; fail(now_ms);
        }
        break;
    }
    default:
        g_st.step = ST_IDLE;
        break;
    }
}
