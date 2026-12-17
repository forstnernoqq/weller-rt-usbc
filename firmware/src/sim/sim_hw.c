/* Host implementation of the BSP (GPIO, timer, ADC, I2C + fake OLED, flash, UART, sys, USB PD PHY + fake PD source). */
#include "sim_hw.h"
#include "sim_core.h"
#include "../bsp/gpio.h"
#include "../bsp/tim_frame.h"
#include "../bsp/uart.h"
#include "../bsp/sys.h"
#include "../bsp/clock.h"
#include "../bsp/flash.h"
#include "../bsp/pd_phy.h"
#include "../config.h"
#include <string.h>

/* ================================ GPIO ================================ */
static uint8_t g_buttons;
static bool g_heater_timer, g_q3, g_led, g_oled_rst;
static int g_oled_rst_pulses;

void sim_set_buttons(uint8_t raw) { g_buttons = raw; }
bool sim_heater_pin_timer(void) { return g_heater_timer; }
bool sim_q3(void) { return g_q3; }
bool sim_led(void) { return g_led; }
int sim_oled_reset_pulses(void) { return g_oled_rst_pulses; }

void sim_gpio_reset(void) { g_buttons = 0; g_heater_timer = false; g_q3 = false; g_led = false; g_oled_rst = false; g_oled_rst_pulses = 0; }

void gpio_init_safe(void) { sim_gpio_reset(); }
void gpio_heater_force_low(void) { g_heater_timer = false; }
void gpio_heater_to_timer(void) { g_heater_timer = true; }
void gpio_q3(bool on) { g_q3 = on; }
bool gpio_q3_is_on(void) { return g_q3; }
void gpio_led(bool on) { g_led = on; }
void gpio_oled_reset(bool asserted)
{
    if (asserted && !g_oled_rst) { g_oled_rst_pulses++; sim_oled_reset(); }    /* the panel loses its state */
    g_oled_rst = asserted;
}
uint8_t gpio_buttons_raw(void) { return g_buttons; }

/* ================================ timer ================================ */
static uint16_t g_carrier, g_carrier_active;
static bool g_out_en;
static uint32_t g_frame_us = FRAME_US;
static int64_t g_phase_override = -1;
static uint32_t g_frame_count;

void sim_frame_set_phase_us(int64_t p) { g_phase_override = p; }
uint16_t sim_heater_carrier_pm(void) { return g_carrier; }
void sim_frame_latch(void) { g_carrier_active = g_carrier; g_frame_count++; }
uint16_t sim_frame_active_carrier_pm(void) { return g_carrier_active; }
void frame_init(uint32_t frame_us, uint32_t t_hole_us, uint32_t t_meas_us)
{
    (void)t_hole_us; (void)t_meas_us;
    g_frame_us = frame_us; g_carrier = g_carrier_active = 0; g_out_en = false;
}
void frame_start(void) {}
void frame_set_carrier_pm(uint16_t pm) { g_carrier = pm > 1000u ? 1000u : pm; }
void frame_output(bool en) { g_out_en = en; if (en) gpio_heater_to_timer(); else gpio_heater_force_low(); }
void frame_force_off(void) { g_out_en = false; g_carrier = 0; g_carrier_active = 0; gpio_heater_force_low(); }
uint32_t frame_phase_us(void)
{
    if (g_phase_override >= 0) return (uint32_t)g_phase_override;
    return (uint32_t)(sim_time_us() % g_frame_us);
}
uint32_t frame_counter(void) { return g_frame_count; }
bool frame_output_enabled(void) { return g_out_en; }

/* ================================ ADC ================================ */
static bool g_adc_started;
void sim_adc_inject(const adc_burst_t *b) { control_on_burst(b); }
bool sim_adc_started(void) { return g_adc_started; }
void sim_adc_clear_started(void) { g_adc_started = false; }
bool adc_init(void) { return true; }
void adc_start_burst(void) { g_adc_started = true; }
bool adc_busy(void) { return false; }

/* ================================ UART ================================ */
static char g_tx[8192];
static size_t g_tx_n;
static char g_rx[256];
static size_t g_rx_h, g_rx_t;

void uart_init(uint32_t baud) { (void)baud; }
size_t uart_write(const void *data, size_t len)
{
    const char *p = (const char *)data;
    size_t n = 0;
    while (n < len && g_tx_n + 1 < sizeof g_tx) g_tx[g_tx_n++] = p[n++];
    g_tx[g_tx_n] = 0;
    return n;
}
int uart_getc(void) { return (g_rx_t == g_rx_h) ? -1 : (unsigned char)g_rx[g_rx_t++]; }
int uart_tx_idle(void) { return 1; }
void sim_uart_rx_str(const char *s) { while (*s && g_rx_h < sizeof g_rx) g_rx[g_rx_h++] = *s++; }
const char *sim_uart_tx_text(void) { return g_tx; }
void sim_uart_tx_clear(void) { g_tx_n = 0; g_tx[0] = 0; g_rx_h = g_rx_t = 0; }

/* ================================ sys ================================ */
bool sim_sys_reset_called;
int sim_bootloader_calls;
int sim_wdg_feeds;
reset_cause_t sys_reset_cause(void) { return RST_POWER; }
const char *sys_reset_cause_str(reset_cause_t c)
{
    static const char *const N[] = { "POWER", "PIN", "IWDG", "SOFT", "BOR", "OTHER" };
    return N[(unsigned)c <= RST_OTHER ? c : RST_OTHER];
}
void sys_reset(void) { sim_sys_reset_called = true; }
void sys_enter_bootloader(void) { gpio_heater_force_low(); gpio_q3(false); sim_bootloader_calls++; }
void sys_boot_mode_clear(void) {}
void sim_sys_reset(void) { sim_sys_reset_called = false; sim_wdg_feeds = 0; sim_bootloader_calls = 0; }
void wdg_init(void) {}
void wdg_feed(void) { sim_wdg_feeds++; }
void sys_uid(uint8_t out[12]) { for (int i = 0; i < 12; i++) out[i] = (uint8_t)(0xA0 + i); }
void sys_wfi(void) {}

/* ================================ I2C + fake devices ================================ */
#define Q_MAX 8
static i2c_job_t *g_q[Q_MAX];
static int g_qn;
static uint32_t g_hz = 100000;
static int g_fail_n;
static i2c_status_t g_fail_st = I2C_NACK;
static bool g_fail_all;
static i2c_status_t g_fail_all_st = I2C_NACK;
static i2c_stats_t g_stats;
int sim_i2c_recover_calls;

/* --- OLED model --- */
static uint8_t g_oled_addr = I2C_ADDR_OLED_A;
uint8_t sim_oled_cmds[512];
int sim_oled_cmd_n;
int sim_oled_data_frames;
static uint8_t g_gddram[8][128];
static uint8_t g_col_start, g_col_end = 127, g_pg_start, g_pg_end = 7, g_col, g_pg;
static bool g_disp_on, g_pump_on, g_data_before_on;
void sim_oled_set_addr(uint8_t a) { g_oled_addr = a; }
bool sim_oled_display_on(void) { return g_disp_on; }
bool sim_oled_charge_pump(void) { return g_pump_on; }
bool sim_oled_ever_data_before_on(void) { return g_data_before_on; }
void sim_oled_reset(void)
{
    memset(g_gddram, 0xA5, sizeof g_gddram);           /* undefined power-up contents */
    sim_oled_cmd_n = 0; sim_oled_data_frames = 0;
    g_col_start = 0; g_col_end = 127; g_pg_start = 0; g_pg_end = 7; g_col = g_pg = 0;
    g_disp_on = g_pump_on = g_data_before_on = false;
}
void sim_oled_get_region(uint8_t *out, uint8_t col_start, uint8_t width, uint8_t pages)
{
    for (int p = 0; p < pages; p++) for (int c = 0; c < width; c++) out[p * width + c] = g_gddram[p & 7][(col_start + c) & 127];
}

static void oled_cmds(const uint8_t *d, uint16_t n)
{
    for (uint16_t i = 0; i < n; i++) {
        if (sim_oled_cmd_n < (int)sizeof sim_oled_cmds) sim_oled_cmds[sim_oled_cmd_n++] = d[i];
        uint8_t c = d[i];
        if (c == 0x21 && i + 2 < n) { g_col_start = d[i + 1]; g_col_end = d[i + 2]; g_col = g_col_start; i += 2; }
        else if (c == 0x22 && i + 2 < n) { g_pg_start = d[i + 1]; g_pg_end = d[i + 2]; g_pg = g_pg_start; i += 2; }
        else if ((c == 0x81 || c == 0xD5 || c == 0xA8 || c == 0xD3 || c == 0xDA || c == 0xD9 || c == 0xDB || c == 0x20) && i + 1 < n) {
            if (sim_oled_cmd_n < (int)sizeof sim_oled_cmds) sim_oled_cmds[sim_oled_cmd_n++] = d[i + 1];
            i++;
        } else if (c == 0x8D && i + 1 < n) {
            if (sim_oled_cmd_n < (int)sizeof sim_oled_cmds) sim_oled_cmds[sim_oled_cmd_n++] = d[i + 1];
            g_pump_on = d[i + 1] == 0x14;
            i++;
        } else if (c == 0xAF) g_disp_on = true;
        else if (c == 0xAE) g_disp_on = false;
    }
}

static void oled_data(const uint8_t *d, uint16_t n)
{
    if (!g_disp_on) g_data_before_on = true;
    for (uint16_t i = 0; i < n; i++) {
        g_gddram[g_pg & 7][g_col & 127] = d[i];
        if (++g_col > g_col_end) { g_col = g_col_start; if (++g_pg > g_pg_end) g_pg = g_pg_start; }
    }
    if (n >= 192) sim_oled_data_frames++;
}

static i2c_status_t device_xfer(i2c_job_t *j)
{
    if (j->addr7 == g_oled_addr && g_oled_addr != 0) {
        if (j->wr_len >= 1) {
            if (j->wr[0] == 0x00) oled_cmds(j->wr + 1, (uint16_t)(j->wr_len - 1));
            else if (j->wr[0] == 0x40) oled_data(j->wr + 1, (uint16_t)(j->wr_len - 1));
        }
        return I2C_OK;
    }
    return I2C_NACK;
}

void i2c_init(uint32_t hz) { g_hz = hz; g_qn = 0; }
void i2c_set_speed(uint32_t hz) { g_hz = hz; }
uint32_t i2c_speed(void) { return g_hz; }
bool i2c_idle(void) { return g_qn == 0; }
void i2c_tick_1ms(void) {}
void i2c_poll(void) {}
const i2c_stats_t *i2c_stats(void) { return &g_stats; }
void i2c_debug_read(i2c_debug_t *d) { d->scl = d->sda = true; d->isr = 0; d->cr1 = 0; d->cr2 = 0; d->timingr = 0; }
uint32_t i2c_est_duration_us(uint16_t bytes) { return (uint32_t)bytes * 9u * 1000000u / g_hz + 50u; }

bool i2c_submit(i2c_job_t *job)
{
    if (g_qn >= Q_MAX) return false;
    for (int i = 0; i < g_qn; i++) if (g_q[i] == job) return false;
    job->status = I2C_OK;
    g_q[g_qn++] = job;
    return true;
}

bool sim_i2c_pump(void)
{
    if (g_qn == 0) return false;
    i2c_job_t *j = g_q[0];
    for (int i = 1; i < g_qn; i++) g_q[i - 1] = g_q[i];
    g_qn--;
    i2c_status_t st;
    if (g_fail_n > 0) { g_fail_n--; st = g_fail_st; }
    else if (g_fail_all) st = g_fail_all_st;
    else st = device_xfer(j);
    j->status = st;
    if (st == I2C_OK) g_stats.jobs_ok++; else { g_stats.jobs_err++; if (st == I2C_NACK) g_stats.nack++; }
    sim_time_advance_us(i2c_est_duration_us((uint16_t)(j->wr_len + j->rd_len)));
    if (j->done) j->done(j, st);
    return true;
}

void sim_i2c_pump_all(void) { int guard = 1000; while (guard-- && sim_i2c_pump()) {} }
bool i2c_wait_idle(uint32_t timeout_ms) { (void)timeout_ms; sim_i2c_pump_all(); return g_qn == 0; }
void i2c_recover(void) { sim_i2c_recover_calls++; g_stats.recoveries++; g_qn = 0; g_fail_n = 0; }
void sim_i2c_fail_next(int n, i2c_status_t st) { g_fail_n = n; g_fail_st = st; }
void sim_i2c_set_fail_all(bool on, i2c_status_t st) { g_fail_all = on; g_fail_all_st = st; }
void sim_i2c_reset(void)
{
    g_qn = 0; g_fail_n = 0; g_fail_all = false; sim_i2c_recover_calls = 0;
    memset(&g_stats, 0, sizeof g_stats);
    sim_oled_reset();
    g_oled_addr = I2C_ADDR_OLED_A;
}


/* ================================ internal flash (the store pages) ================================ */
static uint8_t g_flash[FLASH_STORE_PAGES * FLASH_PAGE_SIZE];
int sim_flash_erases, sim_flash_programs, sim_flash_violations;
static int g_flash_cut = -1;                      /* >= 0: power is lost during the op after this many more */
static bool g_flash_torn;

static void erased_fill(uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) p[i] = (uint8_t)((i & 1u) ? (SIM_FLASH_ERASED & 0xFFu) : (SIM_FLASH_ERASED >> 8)); }
static bool page_erased(const uint8_t *p) { uint8_t e[FLASH_PAGE_SIZE]; erased_fill(e, FLASH_PAGE_SIZE); return memcmp(p, e, FLASH_PAGE_SIZE) == 0; }

void sim_flash_reset(void) { erased_fill(g_flash, sizeof g_flash); sim_flash_erases = sim_flash_programs = sim_flash_violations = 0; g_flash_cut = -1; g_flash_torn = false; }
uint8_t *sim_flash_data(void) { return g_flash; }
void sim_flash_cut_after(int ops, bool torn) { g_flash_cut = ops; g_flash_torn = torn; }
void sim_flash_power_back(void) { g_flash_cut = -1; }

static bool page_ok(uint32_t addr) { return !(addr & (FLASH_PAGE_SIZE - 1u)) && addr >= FLASH_STORE_BASE && addr < FLASH_STORE_BASE + sizeof g_flash; }
const uint8_t *flash_ptr(uint32_t addr) { return g_flash + (addr - FLASH_STORE_BASE); }

bool flash_erase_page(uint32_t addr)
{
    if (!page_ok(addr)) return false;
    uint8_t *p = g_flash + (addr - FLASH_STORE_BASE);
    if (g_flash_cut == 0) { if (g_flash_torn) erased_fill(p, FLASH_PAGE_SIZE / 2u); return false; }   /* power lost during the erase */
    erased_fill(p, FLASH_PAGE_SIZE);
    sim_flash_erases++;
    if (g_flash_cut > 0) g_flash_cut--;
    return true;
}

bool flash_program_page(uint32_t addr, const uint8_t data[FLASH_PAGE_SIZE])
{
    if (!page_ok(addr)) return false;
    uint8_t *p = g_flash + (addr - FLASH_STORE_BASE);
    if (g_flash_cut == 0) { if (g_flash_torn) memcpy(p, data, FLASH_PAGE_SIZE / 2u); return false; }
    if (!page_erased(p)) { sim_flash_violations++; return false; }       /* a page is programmed once after an erase */
    memcpy(p, data, FLASH_PAGE_SIZE);
    sim_flash_programs++;
    if (g_flash_cut > 0) g_flash_cut--;
    return true;
}

/* ================================ USB PD: PHY + a fake source ================================ */
sim_pd_source_t sim_pd;
#define PDQ 12
typedef struct { uint32_t at_ms; pd_msg_t m; } pd_q_t;
static pd_q_t g_pq[PDQ];                         /* scheduled source -> sink messages */
static int g_pqn;
static pd_msg_t g_prx[PDQ];                      /* delivered, not yet read by the sink */
static int g_prxn;
static uint8_t g_src_id, g_selected;
static bool g_hreset;
static uint32_t g_caps_at;                       /* 0: no caps scheduled */
static int g_caps_left;
static uint32_t g_vbus_at;                       /* 0: no transition pending */
static uint16_t g_vbus_next;

static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void src_queue(uint32_t at, uint8_t type, const uint32_t *obj, uint8_t ndo)
{
    if (g_pqn >= PDQ) return;
    pd_q_t *q = &g_pq[g_pqn++];
    q->at_ms = at;
    /* source, DFP, revision of the source */
    const uint16_t h = (uint16_t)((type & 0x1Fu) | (1u << 5) | ((uint32_t)(sim_pd.rev & 3u) << 6) | (1u << 8) |
                                  ((uint32_t)(g_src_id & 7u) << 9) | ((uint32_t)(ndo & 7u) << 12));
    g_src_id = (uint8_t)((g_src_id + 1u) & 7u);
    q->m.data[0] = (uint8_t)h; q->m.data[1] = (uint8_t)(h >> 8);
    for (uint8_t i = 0; i < ndo; i++) wr32(q->m.data + 2 + 4 * i, obj[i]);
    q->m.len = (uint8_t)(2u + 4u * ndo);
}

static void queue_caps(uint32_t at)
{
    uint32_t o[PD_MAX_PDO];
    for (uint8_t i = 0; i < sim_pd.n_pdo; i++) {
        o[i] = ((uint32_t)(sim_pd.pdo[i].mv / 50u) << 10) | (uint32_t)(sim_pd.pdo[i].ma / 10u);
        if (i == 0) o[i] |= (1u << 25) | (1u << 27);                                     /* unconstrained power, USB comm */
    }
    src_queue(at, PD_DATA_SRC_CAP, o, sim_pd.n_pdo);
    sim_pd.caps_tx++;
}

void sim_pd_reset(void)
{
    memset(&sim_pd, 0, sizeof sim_pd);
    sim_pd.rev = 2; sim_pd.cc = 1; sim_pd.ps_rdy_delay_ms = 60;
    g_pqn = g_prxn = 0; g_src_id = 0; g_selected = 0; g_hreset = false; g_caps_at = 0; g_caps_left = 0; g_vbus_at = 0;
}

void sim_pd_plug(const uint16_t *mv, const uint16_t *ma, uint8_t n)
{
    sim_pd_reset();
    sim_pd.attached = true; sim_pd.pd_capable = true; sim_pd.vbus_mv = 5000;
    sim_pd.n_pdo = n > PD_MAX_PDO ? PD_MAX_PDO : n;
    for (uint8_t i = 0; i < sim_pd.n_pdo; i++) { sim_pd.pdo[i].mv = mv[i]; sim_pd.pdo[i].ma = ma[i]; }
    g_caps_at = millis() + 150u; g_caps_left = 50;
}

void sim_pd_plug_plain5v(void)
{
    sim_pd_reset();
    sim_pd.attached = true; sim_pd.pd_capable = false; sim_pd.vbus_mv = 5000;
}

void sim_pd_send_soft_reset(void) { g_src_id = 0; src_queue(millis(), PD_CTRL_SOFT_RESET, NULL, 0); }
void sim_pd_send_caps(void) { queue_caps(millis()); }

void sim_pd_step_ms(uint32_t now)
{
    if (!sim_pd.attached) return;
    if (g_vbus_at && (int32_t)(now - g_vbus_at) >= 0) { sim_pd.vbus_mv = g_vbus_next; g_vbus_at = 0; }
    if (sim_pd.pd_capable && g_caps_left > 0 && g_caps_at && (int32_t)(now - g_caps_at) >= 0 && g_selected) {
        queue_caps(now);
        g_caps_left--;
        g_caps_at = now + 150u;                    /* again unless a Request arrives (nCapsCount) */
    }
    /* deliver due messages; GoodCRC is implicit (the PHY of the sink answers it in hardware) */
    int k = 0;
    for (int i = 0; i < g_pqn; i++) {
        if ((int32_t)(now - g_pq[i].at_ms) >= 0 && g_selected) { if (g_prxn < PDQ) g_prx[g_prxn++] = g_pq[i].m; }
        else g_pq[k++] = g_pq[i];
    }
    g_pqn = k;
}

void pd_phy_init(void) { g_selected = 0; g_prxn = 0; }
uint8_t pd_phy_cc_detect(void) { return sim_pd.attached ? sim_pd.cc : 0u; }
void pd_phy_select(uint8_t cc) { g_selected = cc; }
bool pd_phy_take_hard_reset(void) { bool r = g_hreset; g_hreset = false; return r; }

bool pd_phy_rx(pd_msg_t *m)
{
    if (g_prxn == 0) return false;
    *m = g_prx[0];
    for (int i = 1; i < g_prxn; i++) g_prx[i - 1] = g_prx[i];
    g_prxn--;
    return true;
}

bool pd_phy_tx(const uint8_t *msg, uint8_t len)
{
    if (!sim_pd.attached || !sim_pd.pd_capable || !g_selected || len < 2) return false;
    const uint16_t h = (uint16_t)(msg[0] | (msg[1] << 8));
    const uint8_t type = (uint8_t)(h & 0x1Fu), ndo = (uint8_t)((h >> 12) & 7u);
    const uint32_t now = millis();
    if (ndo == 1 && type == PD_DATA_REQUEST && len >= 6) {
        const uint32_t rdo = (uint32_t)msg[2] | ((uint32_t)msg[3] << 8) | ((uint32_t)msg[4] << 16) | ((uint32_t)msg[5] << 24);
        const uint8_t pos = (uint8_t)((rdo >> 28) & 0xFu);
        const uint16_t op_ma = (uint16_t)(((rdo >> 10) & 0x3FFu) * 10u);
        sim_pd.requests++; sim_pd.last_rdo = rdo;
        g_caps_left = 0;
        if (sim_pd.reject_all || pos == 0 || pos > sim_pd.n_pdo || op_ma > sim_pd.pdo[pos - 1].ma) {
            if (pos == 0 || pos > sim_pd.n_pdo || op_ma > sim_pd.pdo[pos - 1].ma) sim_pd.bad_requests++;
            src_queue(now + 1u, PD_CTRL_REJECT, NULL, 0);
            sim_pd.rejects_tx++;
        } else {
            src_queue(now + 1u, PD_CTRL_ACCEPT, NULL, 0);
            src_queue(now + 1u + sim_pd.ps_rdy_delay_ms, PD_CTRL_PS_RDY, NULL, 0);
            g_vbus_next = sim_pd.pdo[pos - 1].mv;
            g_vbus_at = now + sim_pd.ps_rdy_delay_ms;      /* the voltage settles just before PS_RDY */
        }
    } else if (ndo == 0 && type == PD_CTRL_SOFT_RESET) {
        sim_pd.soft_resets_rx++;
        g_src_id = 0;
        src_queue(now + 1u, PD_CTRL_ACCEPT, NULL, 0);
        g_caps_at = now + 20u; g_caps_left = 50;
    } else if (ndo == 0 && type == PD_CTRL_ACCEPT) {
        g_caps_at = now + 20u; g_caps_left = 50;           /* the sink accepted our soft reset: capabilities again */
    }
    return true;
}
