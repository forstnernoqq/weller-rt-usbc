#include "ssd1306.h"
#include "quiet.h"
#include "../bsp/i2c_bus.h"
#include "../bsp/gpio.h"
#include "../bsp/irq.h"
#include "../config.h"
#include "../lib/fixed.h"
#include "../svc/log.h"
#include <string.h>

#define PRE_INIT_MS      20u
#define VCC_WAIT_MS      100u
#define SOFT_REFRESH_MS  2000u
#define FORCE_PUSH_MS    1000u
#define RETRY_FAILED_MS  5000u
#define RECOVER_AFTER    3u
#define FAIL_AFTER       10u

typedef enum { ST_NONE = 0, ST_PROBE, ST_INIT, ST_CLEAR, ST_ON, ST_WIN, ST_DATA, ST_SOFT, ST_CMD, ST_WAKE1, ST_WAKE2, ST_SLEEP } step_t;

static i2c_job_t g_job;
#define JOB_BYTES_MAX 250u                        /* payload per I2C job (the peripheral moves at most 255 bytes without reload) */
static uint8_t g_tx[1 + JOB_BYTES_MAX];           /* control byte + payload */
static uint8_t g_fb[OLED_FB_MAX];                 /* requested frame */
static uint8_t g_snap[OLED_FB_MAX];               /* the frame being pushed (page by page) */
static uint8_t g_sent[OLED_FB_MAX];               /* last frame the panel has */
static uint8_t g_page;                            /* next page to clear / push */
static display_variant_t g_custom;
static bool g_custom_init;
static bool g_have_sent;
static volatile bool g_busy, g_result;
static volatile i2c_status_t g_status;
static step_t g_step;
static oled_state_t g_state = OLED_UNINIT;
static display_variant_t g_var;      /* the panel variant as configured */
static bool g_flip;
static uint8_t g_var_idx;
static uint8_t g_contrast_level = 1;
static uint8_t g_addr = I2C_ADDR_OLED_A;
static uint8_t g_addr_override;
static uint8_t g_probe_addr;
static uint32_t g_wait_until, g_last_push, g_last_soft, g_retry_at, g_failed_since, g_soft_hold_until;
static bool g_frame_valid, g_contrast_dirty, g_asleep, g_sleep_req, g_wake_req, g_data_next;
static uint8_t g_wake_stage;
static uint32_t g_wake_until;
static uint8_t g_cmd[24];
static uint8_t g_cmd_n;
static bool g_cmd_pending;
static oled_stats_t g_stats;

uint8_t ssd1306_contrast_for_level(uint8_t level)
{
    static const uint8_t C[3] = { 0x3F, 0x8F, 0xCF };
    return C[level > 2 ? 1 : level];
}

uint16_t ssd1306_build_window(const display_variant_t *v, uint8_t *out, uint16_t max)
{
    const uint8_t w[] = { 0x21, v->col_start, (uint8_t)(v->col_start + v->width - 1), 0x22, 0x00, (uint8_t)(v->pages - 1u) };
    if (max < sizeof w) return 0;
    memcpy(out, w, sizeof w);
    return sizeof w;
}

uint16_t ssd1306_build_init(const display_variant_t *v, uint8_t contrast, uint8_t *out, uint16_t max)
{
    const uint8_t s[] = {
        0xAE,                      /* display off */
        0xD5, 0x80,                /* clock divide ratio / oscillator frequency */
        0xA8, v->mux,              /* multiplex ratio (rows - 1) */
        0xD3, v->disp_off,         /* display offset */
        0x40,                      /* start line 0 */
        0x8D, 0x14,                /* charge pump ENABLE (VCC generated internally) */
        0x20, 0x00,                /* horizontal addressing mode */
        v->seg_remap,              /* A1: column 0 = SEG127 */
        v->com_remap,              /* C8: row 0 = top */
        0xDA, v->com_pins,         /* COM pins: sequential, no left/right remap */
        0x81, contrast,            /* contrast */
        0xD9, v->precharge,        /* pre-charge */
        0xDB, v->vcomh,            /* VCOMH deselect */
        0xA4,                      /* follow RAM */
        0xA6,                      /* normal */
        0x21, v->col_start, (uint8_t)(v->col_start + v->width - 1),
        0x22, 0x00, (uint8_t)(v->pages - 1u)
    };
    if (max < sizeof s) return 0;
    memcpy(out, s, sizeof s);
    return sizeof s;
}

uint16_t ssd1306_build_soft_refresh(const display_variant_t *v, uint8_t contrast, uint8_t *out, uint16_t max)
{
    const uint8_t s[] = {
        0xA8, v->mux, 0xD3, v->disp_off, 0x40, 0x8D, 0x14, v->seg_remap, v->com_remap,
        0xDA, v->com_pins, 0x81, contrast, 0xA4, 0xA6,
        0xAF                       /* display ON is idempotent; it heals a panel that lost its state */
    };
    if (max < sizeof s) return 0;
    memcpy(out, s, sizeof s);
    return sizeof s;
}

static void on_done(i2c_job_t *j, i2c_status_t st)
{
    (void)j;
    g_status = st;
    g_result = true;
    g_busy = false;
}

/* Start a write job with the given control byte (0x00 commands, 0x40 data). */
static bool send(uint8_t addr, uint8_t ctrl, const uint8_t *data, uint16_t n, step_t step)
{
    if (g_busy || n + 1u > sizeof g_tx) return false;
    g_tx[0] = ctrl;
    if (data != g_tx + 1) memcpy(g_tx + 1, data, n);
    g_job = (i2c_job_t){ 0 };
    g_job.addr7 = addr;
    g_job.wr = g_tx;
    g_job.wr_len = (uint16_t)(n + 1u);
    g_job.done = on_done;
    g_step = step;
    g_busy = true;
    g_result = false;
    if (!i2c_submit(&g_job)) { g_busy = false; return false; }
    return true;
}

static uint8_t cur_contrast(void) { return ssd1306_contrast_for_level(g_contrast_level); }

/* effective variant: a 180 degree flip toggles the segment and COM remap and moves the column window */
static display_variant_t eff_var(void)
{
    display_variant_t v = g_var;
    if (g_flip) {
        v.seg_remap = (v.seg_remap == 0xA1) ? 0xA0 : 0xA1;
        v.com_remap = (v.com_remap == 0xC8) ? 0xC0 : 0xC8;
        v.col_start = (uint8_t)(128u - v.width - v.col_start);       /* the window mirrors inside the 128 columns of GDDRAM */
    }
    return v;
}

static display_variant_t variant_get(uint8_t idx)
{
    if (idx == DISPLAY_VARIANT_CUSTOM) {
        if (!g_custom_init) { g_custom = display_variants[DISPLAY_VARIANT_CUSTOM]; g_custom_init = true; }
        return g_custom;
    }
    return display_variants[idx];
}

static uint16_t fb_len(void) { return (uint16_t)((uint16_t)g_var.width * g_var.pages); }

/* pages that go into the next job: as many as fit in JOB_BYTES_MAX (a 96x16 frame is one job) */
static uint8_t pages_in_job(void)
{
    uint8_t per = (uint8_t)(JOB_BYTES_MAX / g_var.width);
    if (per == 0) per = 1;
    const uint8_t left = (uint8_t)(g_var.pages - g_page);
    return left < per ? left : per;
}

static bool g_rst;                               /* RES# is held low; released when g_wait_until is reached (v2: PB12) */
#define RESET_LOW_MS 2u

void ssd1306_set_flip(bool flip)
{
    if (flip == g_flip) return;
    g_flip = flip;
    if (g_state == OLED_RUN) { g_have_sent = false; g_last_soft = 0; }   /* the next soft refresh and frame carry the new mapping */
}

void ssd1306_start(uint8_t variant_idx, uint8_t contrast_level, uint32_t now_ms)
{
    if (variant_idx >= DISPLAY_VARIANT_COUNT) variant_idx = 0;
    g_var_idx = variant_idx;
    g_var = variant_get(variant_idx);
    g_contrast_level = contrast_level > 2 ? 1 : contrast_level;
    g_state = OLED_PROBE;
    g_probe_addr = g_addr_override ? g_addr_override : I2C_ADDR_OLED_A;
    g_wait_until = now_ms + PRE_INIT_MS;
    g_have_sent = false;
    g_frame_valid = false;
    g_data_next = false;
    g_wake_stage = 0;
    g_asleep = false;
    g_cmd_pending = false;
    g_busy = false;
    g_failed_since = 0;
    g_stats.fail_count = 0;
    g_rst = false;
}

void ssd1306_reinit(void)
{
    g_stats.reinits++;
    g_state = OLED_PROBE;
    g_probe_addr = g_addr_override ? g_addr_override : I2C_ADDR_OLED_A;
    g_have_sent = false;
    g_data_next = false;
    g_wake_stage = 0;
    g_asleep = false;
    g_cmd_pending = false;
    g_wait_until = 0;
}

void ssd1306_set_variant(uint8_t idx)
{
    if (idx >= DISPLAY_VARIANT_COUNT) return;
    g_var_idx = idx;
    g_var = variant_get(idx);
    if (g_addr_override == 0) g_var.addr7 = g_addr;
    ssd1306_reinit();
}

void ssd1306_set_custom(const display_variant_t *v)
{
    display_variant_t c = *v;
    if (c.width == 0 || c.width > 128u || c.pages == 0 || (uint16_t)c.width * c.pages > OLED_FB_MAX) return;
    if ((uint16_t)c.col_start + c.width > 128u) return;
    g_custom = c; g_custom_init = true;
    ssd1306_set_variant(DISPLAY_VARIANT_CUSTOM);
}

uint8_t ssd1306_width(void) { return g_var.width; }
uint8_t ssd1306_pages(void) { return g_var.pages; }
uint16_t ssd1306_fb_bytes(void) { return fb_len(); }

void ssd1306_suspend_soft_refresh(uint32_t until_ms) { g_soft_hold_until = until_ms; }

void ssd1306_set_addr_override(uint8_t addr7)
{
    g_addr_override = addr7;
    ssd1306_reinit();
}

void ssd1306_submit_frame(const uint8_t *fb)
{
    memcpy(g_fb, fb, fb_len());
    g_frame_valid = true;
}

void ssd1306_set_contrast_level(uint8_t level)
{
    if (level > 2) level = 1;
    if (level != g_contrast_level) { g_contrast_level = level; g_contrast_dirty = true; }
}

void ssd1306_sleep(bool sleep)
{
    if (sleep) g_sleep_req = true; else g_wake_req = true;
}

bool ssd1306_send_raw(const uint8_t *cmds, uint8_t n)
{
    if (g_cmd_pending || n == 0 || n > sizeof g_cmd) return false;
    memcpy(g_cmd, cmds, n);
    g_cmd_n = n;
    g_cmd_pending = true;
    return true;
}

oled_state_t ssd1306_state(void) { return g_state; }
uint8_t ssd1306_addr(void) { return g_addr; }
uint8_t ssd1306_variant(void) { return g_var_idx; }
const oled_stats_t *ssd1306_stats(void) { return &g_stats; }
uint32_t ssd1306_failed_since_ms(void) { return g_state == OLED_FAILED ? g_failed_since : 0; }
bool ssd1306_ready(void) { return g_state == OLED_RUN && g_stats.fail_count == 0; }

const char *ssd1306_state_str(oled_state_t s)
{
    static const char *const N[] = { "UNINIT", "PROBE", "PRE_WAIT", "INIT", "CLEAR", "VCC_WAIT", "ON", "RUN", "FAILED" };
    return N[s <= OLED_FAILED ? s : 0];
}

static void fail_now(uint32_t now)
{
    g_state = OLED_FAILED;
    g_failed_since = now ? now : 1;
    g_retry_at = now + RETRY_FAILED_MS;
    LOGW("oled", "display failed, retry in %u s", (unsigned)(RETRY_FAILED_MS / 1000u));
}

static void on_error(uint32_t now)
{
    g_stats.errors++;
    if (g_stats.fail_count < 255) g_stats.fail_count++;
    if (g_stats.fail_count >= FAIL_AFTER) { fail_now(now); return; }
    if (g_stats.fail_count % RECOVER_AFTER == 0) {
        g_stats.recoveries++;
        i2c_recover();
        g_state = OLED_PRE_WAIT;                 /* full re-init after a hardware reset pulse */
        gpio_oled_reset(true);
        g_rst = true;
        g_wait_until = now + RESET_LOW_MS;
        g_have_sent = false;
        g_data_next = false;
        return;
    }
    /* simple retry: the state is unchanged, the step is re-sent by the task */
    g_data_next = false;
}

static void handle_result(uint32_t now)
{
    g_result = false;
    const bool ok = (g_status == I2C_OK);
    switch (g_step) {
    case ST_PROBE:
        if (ok) {
            g_addr = g_probe_addr;
            g_var.addr7 = g_addr;
            g_state = OLED_PRE_WAIT;
            if (time_reached(now, g_wait_until)) g_wait_until = now;
            LOGI("oled", "found panel at 0x%02x, variant %u", g_addr, (unsigned)g_var_idx);
        } else if (!g_addr_override && g_probe_addr == I2C_ADDR_OLED_A) {
            g_probe_addr = I2C_ADDR_OLED_B;      /* try 0x3D next */
        } else {
            g_stats.errors++;
            fail_now(now);
        }
        break;
    case ST_INIT:
        if (ok) { g_state = OLED_CLEAR; g_page = 0; } else on_error(now);
        break;
    case ST_CLEAR:
        if (!ok) { g_page = 0; on_error(now); }
        else {
            g_page = (uint8_t)(g_page + pages_in_job());
            if (g_page >= g_var.pages) { g_page = 0; g_state = OLED_VCC_WAIT; g_wait_until = now + VCC_WAIT_MS; }
        }
        break;
    case ST_ON:
        if (ok) {
            g_state = OLED_RUN; g_stats.fail_count = 0; g_failed_since = 0;
            g_last_push = now; g_last_soft = now; g_have_sent = false;
        } else on_error(now);
        break;
    case ST_WIN:
        if (ok) { g_data_next = true; g_page = 0; } else on_error(now);
        break;
    case ST_DATA:
        if (!ok) { g_page = 0; on_error(now); }
        else if ((g_page = (uint8_t)(g_page + pages_in_job())) < g_var.pages) g_data_next = true;   /* rest of the same frame */
        else {
            memcpy(g_sent, g_snap, fb_len());                                /* exactly what went out */
            g_have_sent = true; g_last_push = now; g_stats.pushes++; g_stats.fail_count = 0;
            g_page = 0;
        }
        break;
    case ST_SOFT:
        if (ok) { g_last_soft = now; g_stats.soft_refreshes++; g_stats.fail_count = 0; } else on_error(now);
        break;
    default:
        if (!ok) on_error(now);
        break;
    }
}

void ssd1306_task(uint32_t now)
{
    if (g_result) handle_result(now);
    if (g_busy) return;

    uint8_t buf[40];
    switch (g_state) {
    case OLED_UNINIT:
        return;
    case OLED_PROBE: {
        if (!time_reached(now, g_wait_until)) return;
        if (g_rst) { gpio_oled_reset(false); g_rst = false; g_wait_until = now + PRE_INIT_MS; return; }
        const uint8_t probe[1] = { 0xAE };       /* display off: harmless in any state */
        send(g_probe_addr, 0x00, probe, 1, ST_PROBE);
        return;
    }
    case OLED_PRE_WAIT:
        if (!time_reached(now, g_wait_until)) return;
        if (g_rst) { gpio_oled_reset(false); g_rst = false; g_wait_until = now + PRE_INIT_MS; return; }
        g_state = OLED_INIT;
        return;
    case OLED_INIT: {
        display_variant_t ev = eff_var();
        uint16_t n = ssd1306_build_init(&ev, cur_contrast(), buf, sizeof buf);
        send(g_addr, 0x00, buf, n, ST_INIT);
        return;
    }
    case OLED_CLEAR:
        memset(g_tx + 1, 0, (uint16_t)pages_in_job() * g_var.width);     /* clear GDDRAM before the display is switched on */
        send(g_addr, 0x40, g_tx + 1, (uint16_t)((uint16_t)pages_in_job() * g_var.width), ST_CLEAR);
        return;
    case OLED_VCC_WAIT:
        if (time_reached(now, g_wait_until)) g_state = OLED_ON;
        return;
    case OLED_ON: {
        const uint8_t on[1] = { 0xAF };
        send(g_addr, 0x00, on, 1, ST_ON);
        return;
    }
    case OLED_FAILED:
        if (time_reached(now, g_retry_at)) {
            g_stats.fail_count = 0;
            g_state = OLED_PROBE;
            g_probe_addr = g_addr_override ? g_addr_override : I2C_ADDR_OLED_A;
            gpio_oled_reset(true);               /* a panel that stopped answering gets a hardware reset first */
            g_rst = true;
            g_wait_until = now + RESET_LOW_MS;
        }
        return;
    case OLED_RUN:
        break;
    }

    /* ---- RUN ------------------------------------------------------------------------------- */
    if (g_data_next) {                           /* the pages of a frame push, one job each */
        const uint16_t n = (uint16_t)((uint16_t)pages_in_job() * g_var.width);
        if (!quiet_allows(i2c_est_duration_us((uint16_t)(1 + n)))) return;              /* never straddle the ADC burst */
        g_data_next = false;
        send(g_addr, 0x40, g_snap + (uint16_t)g_page * g_var.width, n, ST_DATA);
        return;
    }
    if (g_cmd_pending) {
        g_cmd_pending = false;
        send(g_addr, 0x00, g_cmd, g_cmd_n, ST_CMD);
        return;
    }
    if (g_sleep_req) {
        g_sleep_req = false; g_asleep = true; g_wake_stage = 0;
        const uint8_t c[3] = { 0xAE, 0x8D, 0x10 };     /* display off, charge pump off */
        send(g_addr, 0x00, c, 3, ST_SLEEP);
        return;
    }
    if (g_wake_req) {
        g_wake_req = false;
        const uint8_t c[2] = { 0x8D, 0x14 };
        g_wake_stage = 1;
        g_wake_until = now + VCC_WAIT_MS;
        g_asleep = false;
        g_have_sent = false;
        send(g_addr, 0x00, c, 2, ST_WAKE1);
        return;
    }
    if (g_wake_stage == 1) {                     /* wait for VCC, then display on */
        if (!time_reached(now, g_wake_until)) return;
        g_wake_stage = 0;
        const uint8_t c[1] = { 0xAF };
        send(g_addr, 0x00, c, 1, ST_WAKE2);
        return;
    }
    if (g_asleep) return;

    if (g_contrast_dirty) {
        g_contrast_dirty = false;
        const uint8_t c[2] = { 0x81, cur_contrast() };
        send(g_addr, 0x00, c, 2, ST_CMD);
        return;
    }

    /* frame push: when changed, and at least once a second (heals a corrupted RAM pointer or state) */
    if (g_frame_valid) {
        const bool changed = !g_have_sent || memcmp(g_fb, g_sent, fb_len()) != 0;
        const bool forced = time_reached(now, g_last_push + FORCE_PUSH_MS);
        const uint16_t first = (uint16_t)((JOB_BYTES_MAX / g_var.width ? JOB_BYTES_MAX / g_var.width : 1u) * g_var.width);
        if ((changed || forced) && quiet_allows(i2c_est_duration_us((uint16_t)(8 + 1 + (first < fb_len() ? first : fb_len()))))) {
            memcpy(g_snap, g_fb, fb_len());
            display_variant_t ev = eff_var();
            uint16_t n = ssd1306_build_window(&ev, buf, sizeof buf);
            send(g_addr, 0x00, buf, n, ST_WIN);
            return;
        }
    }

    if (time_reached(now, g_last_soft + SOFT_REFRESH_MS) && (g_soft_hold_until == 0 || time_reached(now, g_soft_hold_until))) {
        display_variant_t ev = eff_var();
        uint16_t n = ssd1306_build_soft_refresh(&ev, cur_contrast(), buf, sizeof buf);
        send(g_addr, 0x00, buf, n, ST_SOFT);
    }
}
