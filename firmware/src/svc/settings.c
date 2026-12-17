#include "settings.h"
#include "../lib/crc16.h"
#include "../lib/fixed.h"
#include "../config.h"
#include <string.h>

#define SAVE_DEBOUNCE_MS 3000u
#define SAVE_MIN_GAP_MS  10000u
#define LAYOUT_VERSION   1

static const store_ops_t *g_ops;
static uint8_t g_shadow[EE_SIZE];     /* what the EEPROM should contain */
static uint8_t g_mirror[EE_SIZE];     /* what the EEPROM contains (as far as we know) */
static settings_t g_set;
static cal_t g_cal;
static tip_profile_t g_tip;
static counters_t g_cnt;
static bool g_tip_block_valid;
static bool g_save_due;
static uint32_t g_save_at;
static uint32_t g_last_save;
static uint32_t g_seq;
static int g_inflight_page = -1;
static uint8_t g_retries;
static bool g_wb_failed;

/* ---- little-endian helpers ------------------------------------------------- */
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | ((uint32_t)get16(p + 2) << 16); }

/* ---- defaults / validation / packing ----------------------------------------- */
void settings_defaults(settings_t *s)
{
    memset(s, 0, sizeof *s);
    s->setpoint_c = 300;
    s->standby_temp_c = 150;
    s->max_temp_c = 400;
    s->boost_delta_c = 0;
    s->boost_s = 30;
    s->duty_cap_pm = 500;
    s->source_max_ma = 3000;
    s->heater_r_mohm = 2000;      /* v2: Weller RT 2.0..2.5 ohm; the low end keeps the source-current cap on the safe side */
    s->power_limit_w = 0;
    s->standby_min = 5;
    s->auto_off_min = 30;
    s->pd_target_v = 9;
    s->tip_index = TIP_INDEX_NONE;
    s->contrast = 1;
    s->flags = SET_FLAG_FLIP | SET_FLAG_SWAP_UD | SET_FLAG_AUTO_DIM;   /* v2 panel: display turned 180, SW1 = + and SW3 = - */
}

static bool in_list_u8(uint8_t v, const uint8_t *list, size_t n)
{
    for (size_t i = 0; i < n; i++) if (list[i] == v) return true;
    return false;
}

void settings_validate(settings_t *s)
{
    static const uint8_t standby_ok[] = { 0, 1, 2, 3, 5, 10, 15, 20, 30 };
    static const uint8_t off_ok[] = { 0, 10, 20, 30, 60 };
    s->setpoint_c = (int16_t)clamp_i32(s->setpoint_c, SETPOINT_MIN_C, SETPOINT_MAX_C);
    s->standby_temp_c = (int16_t)clamp_i32(s->standby_temp_c, 100, 250);
    s->max_temp_c = (int16_t)clamp_i32(s->max_temp_c, 200, SETPOINT_MAX_C);
    if (s->boost_delta_c != 0) s->boost_delta_c = (int16_t)clamp_i32(s->boost_delta_c, 20, 100);
    s->boost_s = (uint16_t)clamp_i32(s->boost_s, 10, 120);
    s->duty_cap_pm = (uint16_t)clamp_i32(s->duty_cap_pm, 100, 1000);
    s->source_max_ma = (uint16_t)clamp_i32(s->source_max_ma, 500, 6000);
    if (s->heater_r_mohm > 20000) s->heater_r_mohm = 20000;
    if (s->power_limit_w > 60) s->power_limit_w = 60;
    if (!in_list_u8(s->standby_min, standby_ok, sizeof standby_ok)) s->standby_min = 5;
    if (!in_list_u8(s->auto_off_min, off_ok, sizeof off_ok)) s->auto_off_min = 30;
    if (s->pd_target_v != 9 && s->pd_target_v != 12 && s->pd_target_v != 15) s->pd_target_v = 9;
    if ((uint32_t)s->pd_target_v * 1000u > PD_MAX_MV) s->pd_target_v = (PD_MAX_MV >= 12000) ? 12 : 9;
    if (s->tip_index != TIP_INDEX_NONE && s->tip_index > TIP_INDEX_MEASURED) s->tip_index = TIP_INDEX_NONE;
    if (s->contrast > 2) s->contrast = 1;
    s->flags &= 0x1Fu;
}

void settings_pack(const settings_t *s, uint8_t out[SETTINGS_PAYLOAD])
{
    memset(out, 0, SETTINGS_PAYLOAD);
    put16(out + 0, (uint16_t)s->setpoint_c);
    put16(out + 2, (uint16_t)s->standby_temp_c);
    put16(out + 4, (uint16_t)s->max_temp_c);
    put16(out + 6, (uint16_t)s->boost_delta_c);
    put16(out + 8, s->boost_s);
    put16(out + 10, s->duty_cap_pm);
    put16(out + 12, s->source_max_ma);
    put16(out + 14, s->heater_r_mohm);
    out[16] = s->power_limit_w;
    out[17] = s->standby_min;
    out[18] = s->auto_off_min;
    out[19] = s->pd_target_v;
    out[20] = s->tip_index;
    out[21] = s->contrast;
    out[22] = s->flags;
}

void settings_unpack(settings_t *s, const uint8_t in[SETTINGS_PAYLOAD])
{
    s->setpoint_c = (int16_t)get16(in + 0);
    s->standby_temp_c = (int16_t)get16(in + 2);
    s->max_temp_c = (int16_t)get16(in + 4);
    s->boost_delta_c = (int16_t)get16(in + 6);
    s->boost_s = get16(in + 8);
    s->duty_cap_pm = get16(in + 10);
    s->source_max_ma = get16(in + 12);
    s->heater_r_mohm = get16(in + 14);
    s->power_limit_w = in[16];
    s->standby_min = in[17];
    s->auto_off_min = in[18];
    s->pd_target_v = in[19];
    s->tip_index = in[20];
    s->contrast = in[21];
    s->flags = in[22];
}

/* ---- block (de)serialisation ---------------------------------------------------- */
static void block_seal(uint8_t *blk, size_t size)
{
    put16(blk + size - 2, crc16_ccitt(blk, size - 2));
}

static bool block_valid(const uint8_t *blk, size_t size)
{
    return crc16_ccitt(blk, size - 2) == get16(blk + size - 2);
}

static bool all_ff(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) if (p[i] != 0xFF) return false;
    return true;
}

static void pack_header(uint8_t *h, uint8_t var_idx, uint8_t var_addr)
{
    memset(h, 0, 16);
    memcpy(h, "WRT1", 4);
    h[4] = LAYOUT_VERSION;
    h[6] = var_idx;
    h[7] = var_addr;
    block_seal(h, 16);
}

static void pack_cal(uint8_t *b, const cal_t *c)
{
    memset(b, 0, 48);
    put32(b + 0, (uint32_t)c->zero_nv);
    put32(b + 4, (uint32_t)c->gain_ppm);
    put16(b + 8, (uint16_t)c->cj_offset_cdeg);
    put16(b + 10, c->flags);
    put32(b + 12, c->cal_count);
    block_seal(b, 48);
}

static void unpack_cal(cal_t *c, const uint8_t *b)
{
    c->zero_nv = (int32_t)get32(b + 0);
    c->gain_ppm = (int32_t)get32(b + 4);
    c->cj_offset_cdeg = (int16_t)get16(b + 8);
    c->flags = get16(b + 10);
    c->cal_count = get32(b + 12);
    c->gain_ppm = clamp_i32(c->gain_ppm, -CAL_GAIN_LIMIT_PPM, CAL_GAIN_LIMIT_PPM);
}

static void pack_tip(uint8_t *b, const tip_profile_t *t)
{
    memset(b, 0, 48);
    memcpy(b, t->name, 8);
    put16(b + 8, t->t_max_c);
    put16(b + 10, t->heater_r_mohm);
    b[12] = t->n;
    for (uint8_t i = 0; i < t->n && i < TIP_MEASURED_MAX; i++) {
        put16(b + 14 + 6 * i, (uint16_t)(t->t_cdeg[i] / 10));
        put32(b + 16 + 6 * i, (uint32_t)t->emf_nv[i]);
    }
    block_seal(b, 48);
}

static bool unpack_tip(tip_profile_t *t, const uint8_t *b)
{
    if (b[12] == 0 || b[12] > TIP_MEASURED_MAX) return false;
    memset(t, 0, sizeof *t);
    memcpy(t->name, b, 8);
    t->name[8] = 0;
    t->kind = TIP_KIND_MEASURED;
    t->t_max_c = get16(b + 8);
    t->heater_r_mohm = get16(b + 10);
    t->n = b[12];
    int32_t pt = 0, pe = 0;
    for (uint8_t i = 0; i < t->n; i++) {
        t->t_cdeg[i] = (int32_t)get16(b + 14 + 6 * i) * 10;
        t->emf_nv[i] = (int32_t)get32(b + 16 + 6 * i);
        if (t->t_cdeg[i] <= pt || t->emf_nv[i] <= pe) return false;   /* must be increasing */
        pt = t->t_cdeg[i]; pe = t->emf_nv[i];
    }
    if (t->t_max_c < 150 || t->t_max_c > 500) t->t_max_c = 450;
    return true;
}

static void pack_counters(uint8_t *b, const counters_t *c)
{
    memset(b, 0, 16);
    put16(b + 0, c->boots);
    put32(b + 2, c->heater_minutes);
    b[6] = c->last_fault;
    b[7] = c->last_reset;
    block_seal(b, 16);
}

/* ---- slot handling ----------------------------------------------------------------- */
static bool slot_valid(const uint8_t *slot) { return block_valid(slot, EE_SLOT_SIZE); }

static bool seq_newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

static void compose_slot(uint8_t *slot, uint32_t seq, const settings_t *s)
{
    memset(slot, 0, EE_SLOT_SIZE);
    put32(slot, seq);
    settings_pack(s, slot + 4);
    block_seal(slot, EE_SLOT_SIZE);
}

/* ---- public API ----------------------------------------------------------------------- */
void settings_init(const store_ops_t *ops)
{
    g_ops = ops;
    settings_defaults(&g_set);
    cal_default(&g_cal);
    tip_default_weller_rt(&g_tip);
    memset(&g_cnt, 0, sizeof g_cnt);
    memset(g_shadow, 0xFF, sizeof g_shadow);
    memset(g_mirror, 0xFF, sizeof g_mirror);
    g_tip_block_valid = false;
    g_save_due = false;
    g_seq = 0;
    g_inflight_page = -1;
    g_wb_failed = false;
    g_last_save = (uint32_t)(0u - SAVE_MIN_GAP_MS);   /* the first save is not rate limited */
}

load_result_t settings_load(void)
{
    load_result_t r = { 0 };
    uint8_t *img = g_shadow;                                   /* read straight into the shadow copy */
    if (!g_ops || !g_ops->read(0, img, 128) || !g_ops->read(128, img + 128, 128)) {
        memset(g_shadow, 0xFF, sizeof g_shadow);
        r.eeprom_ok = false;
        r.settings_defaulted = r.cal_defaulted = r.tip_defaulted = true;
        return r;
    }
    r.eeprom_ok = true;
    memcpy(g_mirror, g_shadow, EE_SIZE);
    r.blank = all_ff(img, EE_SIZE);

    const bool hdr_ok = memcmp(img, "WRT1", 4) == 0 && block_valid(img, 16);
    const uint8_t *sa = img + EE_OFF_SLOT_A, *sb = img + EE_OFF_SLOT_B;
    bool va = slot_valid(sa), vb = slot_valid(sb);
    const uint8_t *best = 0;
    if (va && vb) best = seq_newer(get32(sb), get32(sa)) ? sb : sa;
    else if (va) best = sa;
    else if (vb) best = sb;

    if (best) {
        settings_unpack(&g_set, best + 4);
        g_seq = get32(best);
        settings_validate(&g_set);
    } else {
        settings_defaults(&g_set);
        r.settings_defaulted = true;
        g_seq = 0;
    }

    const uint8_t *cb = img + EE_OFF_CAL;
    if (block_valid(cb, 48)) unpack_cal(&g_cal, cb);
    else { cal_default(&g_cal); r.cal_defaulted = true; }

    const uint8_t *tb = img + EE_OFF_TIP;
    g_tip_block_valid = block_valid(tb, 48) && unpack_tip(&g_tip, tb);
    if (!g_tip_block_valid) { tip_default_weller_rt(&g_tip); r.tip_defaulted = true; }

    const uint8_t *nb = img + EE_OFF_COUNTERS;
    if (block_valid(nb, 16)) {
        g_cnt.boots = get16(nb + 0);
        g_cnt.heater_minutes = get32(nb + 2);
        g_cnt.last_fault = nb[6];
        g_cnt.last_reset = nb[7];
    }

    if (!r.blank) {
        /* a non-blank EEPROM must carry a valid header and at least a valid slot */
        r.corrupted = !hdr_ok || (!va && !vb) || (r.cal_defaulted && !all_ff(cb, 48)) ||
                      (r.tip_defaulted && !all_ff(tb, 48));
    }
    return r;
}

const settings_t *settings_get(void) { return &g_set; }
const cal_t *cal_get(void) { return &g_cal; }
const counters_t *counters_get(void) { return &g_cnt; }

static void ensure_header(void)
{
    if (memcmp(g_shadow, "WRT1", 4) != 0 || !block_valid(g_shadow, 16))
        pack_header(g_shadow, 0xFF, 0);
}

void settings_update(const settings_t *s, uint32_t now_ms)
{
    settings_t t = *s;
    settings_validate(&t);
    g_set = t;
    g_save_due = true;
    g_save_at = now_ms + SAVE_DEBOUNCE_MS;
}

void cal_store(const cal_t *c)
{
    g_cal = *c;
    ensure_header();
    pack_cal(g_shadow + EE_OFF_CAL, &g_cal);
}

void tip_store_measured(const tip_profile_t *t)
{
    g_tip = *t;
    g_tip_block_valid = true;
    ensure_header();
    pack_tip(g_shadow + EE_OFF_TIP, &g_tip);
    g_set.tip_index = TIP_INDEX_MEASURED;
    g_save_due = true;
    g_save_at = 0;
}

void counters_store(const counters_t *c)
{
    g_cnt = *c;
    ensure_header();
    pack_counters(g_shadow + EE_OFF_COUNTERS, &g_cnt);
}

const tip_profile_t *tip_get(void)
{
    static tip_profile_t def;
    static tip_profile_t out;
    tip_default_weller_rt(&def);
    def.heater_r_mohm = g_set.heater_r_mohm;
    if (g_set.tip_index == TIP_INDEX_MEASURED && g_tip_block_valid) {
        out = g_tip;
        out.heater_r_mohm = g_set.heater_r_mohm;
        return &out;
    }
    return &def;
}

void settings_set_display_variant(uint8_t idx, uint8_t addr7)
{
    pack_header(g_shadow, idx, addr7);
}

bool settings_get_display_variant(uint8_t *idx, uint8_t *addr7)
{
    if (memcmp(g_shadow, "WRT1", 4) != 0 || !block_valid(g_shadow, 16) || g_shadow[6] == 0xFF) return false;
    *idx = g_shadow[6];
    *addr7 = g_shadow[7];
    return true;
}

bool settings_tip_ready(void)
{
    if (g_set.tip_index == TIP_INDEX_NONE) return false;
    if (!(g_cal.flags & CAL_F_ZERO)) return false;
    if (g_set.tip_index == TIP_INDEX_MEASURED) return g_tip_block_valid;
    return (g_cal.flags & CAL_F_GAIN) != 0;
}

bool settings_has_measured_tip(void) { return g_tip_block_valid; }

bool settings_tip_usable(void)
{
    return g_set.tip_index != TIP_INDEX_NONE && (g_cal.flags & CAL_F_ZERO) != 0;
}

void settings_factory_reset(uint32_t now_ms)
{
    settings_defaults(&g_set);
    cal_default(&g_cal);
    tip_default_weller_rt(&g_tip);
    g_tip_block_valid = false;
    memset(g_shadow, 0xFF, sizeof g_shadow);
    pack_header(g_shadow, 0xFF, 0);
    pack_cal(g_shadow + EE_OFF_CAL, &g_cal);
    g_save_due = true;
    g_save_at = now_ms;
    g_last_save = now_ms - SAVE_MIN_GAP_MS;
    /* erase the stale tip block and slot images on the next write-back */
    memset(g_shadow + EE_OFF_SLOT_A, 0xFF, 2 * EE_SLOT_SIZE);
    memset(g_shadow + EE_OFF_TIP, 0xFF, 48);
    g_seq = 0;
}

/* ---- write-back engine ------------------------------------------------------------------ */
static int next_dirty_page(void)
{
    for (int p = 0; p < EE_SIZE / EE_PAGE; p++)
        if (memcmp(g_shadow + p * EE_PAGE, g_mirror + p * EE_PAGE, EE_PAGE) != 0) return p;
    return -1;
}

bool settings_save_pending(void)
{
    return g_save_due || g_inflight_page >= 0 || next_dirty_page() >= 0;
}

uint8_t settings_shadow_byte(uint16_t off) { return off < EE_SIZE ? g_shadow[off] : 0; }

void settings_task(uint32_t now_ms)
{
    if (!g_ops) return;

    /* 1. finish an in-flight page */
    if (g_inflight_page >= 0) {
        if (g_ops->busy()) return;
        if (g_ops->last_ok()) {
            memcpy(g_mirror + g_inflight_page * EE_PAGE, g_shadow + g_inflight_page * EE_PAGE, EE_PAGE);
            g_retries = 0;
        } else if (++g_retries > 3) {
            g_wb_failed = true;                 /* give up on this page for now */
            memcpy(g_mirror + g_inflight_page * EE_PAGE, g_shadow + g_inflight_page * EE_PAGE, EE_PAGE);
        }
        g_inflight_page = -1;
    }

    /* 2. compose a new settings slot once the previous one is completely written */
    if (g_save_due && time_reached(now_ms, g_save_at) && time_reached(now_ms, g_last_save + SAVE_MIN_GAP_MS) &&
        next_dirty_page() < 0) {
        ensure_header();
        const uint8_t *sa = g_shadow + EE_OFF_SLOT_A, *sb = g_shadow + EE_OFF_SLOT_B;
        bool va = slot_valid(sa), vb = slot_valid(sb);
        uint8_t *target;
        uint32_t seq;
        if (va && vb) {
            bool b_newer = seq_newer(get32(sb), get32(sa));
            target = b_newer ? g_shadow + EE_OFF_SLOT_A : g_shadow + EE_OFF_SLOT_B;
            seq = (b_newer ? get32(sb) : get32(sa)) + 1u;
        } else if (va) { target = g_shadow + EE_OFF_SLOT_B; seq = get32(sa) + 1u; }
        else if (vb) { target = g_shadow + EE_OFF_SLOT_A; seq = get32(sb) + 1u; }
        else { target = g_shadow + EE_OFF_SLOT_A; seq = g_seq + 1u; }
        compose_slot(target, seq, &g_set);
        g_seq = seq;
        g_save_due = false;
        g_last_save = now_ms;
    }

    /* 3. start the next page write (ascending address: block CRCs go last) */
    int p = next_dirty_page();
    if (p >= 0 && !g_ops->busy()) {
        if (g_ops->page_write((uint16_t)(p * EE_PAGE), g_shadow + p * EE_PAGE, EE_PAGE))
            g_inflight_page = p;
    }
}
