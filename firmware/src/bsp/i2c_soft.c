#include "i2c_bus.h"
#include "board.h"
#include "clock.h"
#include "tim_frame.h"
#include "../config.h"

/* Software I2C master on PB3 (SDA) / PB4 (SCL), external 4k7 pull-ups. The CH32X035 has no open-drain output mode, so a line is
 * driven low by switching it to a push-pull output with OUTDR = 0 and released by switching it to an input.
 * i2c_poll() runs in the main loop: it clocks whole bytes for at most POLL_BUDGET_US and never inside the ADC window, so the
 * interrupts (frame timer, ADC, USB PD) are never delayed by it. A paused transfer simply holds SCL low. */
#define QMAX            8
#define POLL_BUDGET_US  600u
#define JOB_TIMEOUT_MS  100u
#define STRETCH_US      500u

static i2c_job_t *g_q[QMAX];
static uint8_t g_qn;
static uint32_t g_hz = 400000u, g_half_us = 1u;
static i2c_stats_t g_stats;
static volatile uint32_t g_job_ms;

enum { S_START = 0, S_ADDR_W, S_WR, S_RESTART, S_ADDR_R, S_RD, S_STOP };
static uint8_t g_st;
static uint16_t g_idx;

static void sda(bool high) { gpio_cfg_pin(GPIOB, PIN_SDA, high ? CFG_FLOAT : CFG_OUT); }
static void scl_low(void) { gpio_cfg_pin(GPIOB, PIN_SCL, CFG_OUT); }
static bool sda_in(void) { return (GPIOB->INDR >> PIN_SDA) & 1u; }
static bool scl_in(void) { return (GPIOB->INDR >> PIN_SCL) & 1u; }
static void half(void) { delay_us(g_half_us); }

static bool scl_high(void)                       /* release SCL and wait for it (clock stretching) */
{
    gpio_cfg_pin(GPIOB, PIN_SCL, CFG_FLOAT);
    uint32_t t = 0;
    while (!scl_in()) { delay_us(1); if (++t > STRETCH_US) return false; }
    return true;
}

static bool start(void)
{
    sda(true);
    if (!scl_high()) return false;
    half();
    if (!sda_in()) return false;                 /* somebody holds SDA */
    sda(false); half();
    scl_low(); half();
    return true;
}

static bool stop(void)
{
    sda(false); half();
    const bool ok = scl_high();
    half();
    sda(true); half();
    return ok;
}

/* returns 0 = ACK, 1 = NACK, -1 = timeout */
static int write_byte(uint8_t b)
{
    for (int i = 7; i >= 0; i--) {
        sda(((b >> i) & 1u) != 0);
        half();
        if (!scl_high()) return -1;
        half();
        scl_low();
    }
    sda(true); half();
    if (!scl_high()) return -1;
    const bool nack = sda_in();
    half();
    scl_low();
    return nack ? 1 : 0;
}

static int read_byte(bool ack, uint8_t *out)
{
    uint8_t b = 0;
    sda(true);
    for (int i = 0; i < 8; i++) {
        half();
        if (!scl_high()) return -1;
        b = (uint8_t)((b << 1) | (sda_in() ? 1u : 0u));
        half();
        scl_low();
    }
    sda(!ack); half();
    if (!scl_high()) return -1;
    half();
    scl_low();
    sda(true);
    *out = b;
    return 0;
}

static void finish(i2c_status_t st)
{
    i2c_job_t *j = g_q[0];
    for (uint8_t i = 1; i < g_qn; i++) g_q[i - 1] = g_q[i];
    g_qn--;
    g_st = S_START; g_idx = 0; g_job_ms = 0;
    if (st == I2C_OK) g_stats.jobs_ok++;
    else { g_stats.jobs_err++; if (st == I2C_NACK) g_stats.nack++; else if (st == I2C_TIMEOUT) g_stats.timeouts++; else g_stats.buserr++; }
    j->status = st;
    if (j->done) j->done(j, st);
}

static void fail(i2c_status_t st) { (void)stop(); finish(st); }

static void bus_free(void)                       /* up to 9 clocks until a stuck slave releases SDA, then STOP */
{
    sda(true);
    for (int i = 0; i < 9 && !sda_in(); i++) { scl_low(); delay_us(5); (void)scl_high(); delay_us(5); }
    (void)stop();
}

void i2c_init(uint32_t hz)
{
    i2c_set_speed(hz);
    g_qn = 0; g_st = S_START; g_idx = 0;
    sda(true);
    gpio_cfg_pin(GPIOB, PIN_SCL, CFG_FLOAT);
}

void i2c_set_speed(uint32_t hz)
{
    g_hz = hz >= 400000u ? 400000u : 100000u;
    g_half_us = g_hz >= 400000u ? 1u : 5u;
}

uint32_t i2c_speed(void) { return g_hz; }
bool i2c_idle(void) { return g_qn == 0; }
const i2c_stats_t *i2c_stats(void) { return &g_stats; }
uint32_t i2c_est_duration_us(uint16_t bytes) { return (uint32_t)bytes * (g_half_us * 2u + 2u) * 9u + 50u; }

bool i2c_submit(i2c_job_t *job)
{
    if (g_qn >= QMAX) return false;
    for (uint8_t i = 0; i < g_qn; i++) if (g_q[i] == job) return false;
    job->status = I2C_OK;
    g_q[g_qn++] = job;
    return true;
}

void i2c_tick_1ms(void) { if (g_qn) g_job_ms++; }

static bool quiet_now(uint32_t need_us)
{
    const uint32_t t_meas = FRAME_US - T_BURST_US - T_GUARD_US;
    const uint32_t ph = frame_phase_us();
    const uint32_t from = t_meas - 300u, to = t_meas + T_BURST_US + 300u;
    return !(ph + need_us >= from && ph <= to);
}

void i2c_poll(void)
{
    if (g_qn == 0) return;
    if (g_job_ms > JOB_TIMEOUT_MS) { fail(I2C_TIMEOUT); return; }
    const uint32_t t0 = micros();
    const uint32_t byte_us = (g_half_us * 2u + 2u) * 9u + 10u;
    while (g_qn && (micros() - t0) + byte_us < POLL_BUDGET_US && quiet_now(byte_us)) {
        i2c_job_t *j = g_q[0];
        int r;
        switch (g_st) {
        case S_START:
            if (!start()) { bus_free(); finish(I2C_BUSERR); return; }
            g_st = (j->wr_len || !j->rd_len) ? S_ADDR_W : S_ADDR_R;
            break;
        case S_ADDR_W:
            r = write_byte((uint8_t)(j->addr7 << 1));
            if (r) { fail(r < 0 ? I2C_TIMEOUT : I2C_NACK); break; }
            g_idx = 0;
            g_st = j->wr_len ? S_WR : (j->rd_len ? S_RESTART : S_STOP);
            break;
        case S_WR:
            r = write_byte(j->wr[g_idx]);
            if (r) { fail(r < 0 ? I2C_TIMEOUT : I2C_NACK); break; }
            if (++g_idx >= j->wr_len) g_st = j->rd_len ? S_RESTART : S_STOP;
            break;
        case S_RESTART:
            sda(true); half();
            if (!scl_high()) { fail(I2C_TIMEOUT); break; }
            half(); sda(false); half(); scl_low(); half();
            g_st = S_ADDR_R;
            break;
        case S_ADDR_R:
            r = write_byte((uint8_t)((j->addr7 << 1) | 1u));
            if (r) { fail(r < 0 ? I2C_TIMEOUT : I2C_NACK); break; }
            g_idx = 0;
            g_st = S_RD;
            break;
        case S_RD:
            if (read_byte(g_idx + 1u < j->rd_len, &j->rd[g_idx]) < 0) { fail(I2C_TIMEOUT); break; }
            if (++g_idx >= j->rd_len) g_st = S_STOP;
            break;
        case S_STOP:
        default:
            finish(stop() ? I2C_OK : I2C_TIMEOUT);
            break;
        }
    }
}

bool i2c_wait_idle(uint32_t timeout_ms)
{
    const uint32_t t0 = millis();
    while (g_qn && (millis() - t0) < timeout_ms) i2c_poll();
    return g_qn == 0;
}

void i2c_recover(void)
{
    g_stats.recoveries++;
    g_qn = 0; g_st = S_START; g_idx = 0; g_job_ms = 0;  /* queued jobs are dropped (the display driver restarts its sequence) */
    bus_free();
}

void i2c_debug_read(i2c_debug_t *d)
{
    d->scl = scl_in(); d->sda = sda_in();
    d->isr = 0; d->cr1 = 0; d->cr2 = 0; d->timingr = g_hz;
}
