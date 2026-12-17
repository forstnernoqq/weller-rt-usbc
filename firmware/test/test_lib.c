#include "test.h"
#include "../src/lib/crc16.h"
#include "../src/lib/ringbuf.h"
#include "../src/lib/fixed.h"
#include "../src/lib/pid.h"
#include "../src/lib/carrier.h"
#include "../src/svc/filter.h"
#include "../src/svc/log.h"
#include "../src/svc/sched.h"
#include "../src/sim/sim_core.h"

static void test_crc(void)
{
    CHECK_EQ(crc16_ccitt("123456789", 9), 0x29B1);
    CHECK_EQ(crc16_ccitt("", 0), 0xFFFF);
    CHECK_EQ(crc32_ieee("123456789", 9), 0xCBF43926u);
}

static void test_ringbuf(void)
{
    uint8_t st[8];
    ringbuf_t rb;
    rb_init(&rb, st, 8);
    uint8_t b;
    CHECK(!rb_get(&rb, &b));
    for (int i = 0; i < 7; i++) CHECK(rb_put(&rb, (uint8_t)i));
    CHECK(!rb_put(&rb, 99));                 /* full: one slot stays free */
    CHECK_EQ(rb_count(&rb), 7);
    for (int i = 0; i < 7; i++) { CHECK(rb_get(&rb, &b)); CHECK_EQ(b, i); }
    CHECK(rb_put(&rb, 5)); CHECK(rb_get(&rb, &b)); CHECK_EQ(b, 5);   /* wrap-around */
}

static void test_fixed(void)
{
    CHECK_EQ(clamp_i32(5, 0, 3), 3);
    CHECK_EQ(clamp_i32(-5, 0, 3), 0);
    CHECK_EQ(div_round_i64(7, 2), 4);
    CHECK_EQ(div_round_i64(-7, 2), -4);
    CHECK_EQ(sat_i32(1LL << 40), INT32_MAX);
    CHECK(time_reached(5, 5));
    CHECK(!time_reached(4, 5));
    CHECK(time_reached(2, 0xFFFFFFF0u));     /* wrap-around */
}

static void test_filter(void)
{
    uint16_t v[8] = { 100, 102, 98, 101, 5000, 99, 100, 0 };
    CHECK_NEAR(filt_trimmed_mean_u16(v, 8, 1), 100, 2);   /* drops 0 and 5000 */
    uint16_t one[1] = { 77 };
    CHECK_EQ(filt_trimmed_mean_u16(one, 1, 1), 77);
    iir_t f; iir_reset(&f);
    CHECK_EQ(iir_update(&f, 1000, 3), 1000);              /* first sample initialises */
    for (int i = 0; i < 200; i++) iir_update(&f, 0, 3);
    CHECK_NEAR(f.y, 0, 8);
}

static void test_printf(void)
{
    char b[48];
    mini_snprintf(b, sizeof b, "%d|%5d|%-5d|%05d|%u|%x|%X|%c|%s|%%", -42, 42, 42, 42, 4000000000u, 255, 255, 'z', "ok");
    CHECK_STR(b, "-42|   42|42   |00042|4000000000|ff|FF|z|ok|%");
    mini_snprintf(b, sizeof b, "%ld %lu", -2147483647L - 1, 4294967295UL);
    CHECK_STR(b, "-2147483648 4294967295");
    char small[6];
    int n = mini_snprintf(small, sizeof small, "%s", "truncate-me");
    CHECK_EQ(n, 11);
    CHECK_STR(small, "trunc");
}

static int g_ran[3];
static void t0(uint32_t now) { (void)now; g_ran[0]++; }
static void t1(uint32_t now) { (void)now; g_ran[1]++; }
static void test_sched(void)
{
    sched_task_t tasks[2] = { { "a", 10, 0, t0 }, { "b", 100, 0, t1 } };
    sched_init(tasks, 2, 0);
    for (uint32_t ms = 0; ms <= 1000; ms++) sched_run(tasks, 2, ms);
    CHECK_EQ(g_ran[0], 100);
    CHECK_EQ(g_ran[1], 10);
    /* a long stall must not cause a burst of catch-up runs */
    g_ran[0] = 0;
    sched_run(tasks, 2, 5000);
    CHECK_EQ(g_ran[0], 1);
    soft_timer_t t; timer_start(&t, 100, 50);
    CHECK(!timer_expired(&t, 149)); CHECK(timer_expired(&t, 150)); CHECK(!timer_expired(&t, 151));
}

/* ---- PID against a first-order thermal plant ----------------------------------------- */
typedef struct { double T, C, k, Ta, P; } plant_t;

static void plant_step(plant_t *p, double duty_pm, double dt)
{
    double pw = p->P * duty_pm / 1000.0;
    p->T += (pw - p->k * (p->T - p->Ta)) / p->C * dt;
}

static void test_pid(void)
{
    pid_cfg_t cfg; pid_default_cfg(&cfg);
    pid_state_t st; pid_reset(&st);
    plant_t pl = { 25.0, 0.5, 0.05, 25.0, 27.0 };
    const int32_t sp = 30000;                       /* 300.00 C */
    double max_t = 0;
    uint16_t duty = 0;
    int reached_ms = -1;
    for (int i = 0; i < 20 * 120; i++) {            /* 120 s at 50 ms */
        duty = pid_step(&cfg, &st, sp, (int32_t)(pl.T * 100.0), 2500, 1000, 50);
        plant_step(&pl, duty, 0.05);
        if (pl.T > max_t) max_t = pl.T;
        if (reached_ms < 0 && pl.T >= 297.0) reached_ms = i * 50;
    }
    CHECK(reached_ms > 0 && reached_ms < 20000);     /* heats up in < 20 s */
    CHECK(max_t < 312.0);                            /* overshoot < 12 K */
    CHECK_NEAR(pl.T, 300.0, 2.0);                    /* steady state within 2 K */
    CHECK(duty > 300 && duty < 700);                 /* ~51 % needed to hold 300 C */
}

static void test_pid_limits(void)
{
    pid_cfg_t cfg; pid_default_cfg(&cfg);
    pid_state_t st; pid_reset(&st);
    /* far below the setpoint: open loop at the cap, slew limited */
    uint16_t d1 = pid_step(&cfg, &st, 30000, 2500, 2500, 400, 50);
    CHECK_EQ(d1, 250);                               /* slew 250 per step */
    uint16_t d2 = pid_step(&cfg, &st, 30000, 2500, 2500, 400, 50);
    CHECK_EQ(d2, 400);                               /* cap */
    /* above the setpoint: output falls to zero without a slew limit */
    pid_reset(&st);
    for (int i = 0; i < 10; i++) pid_step(&cfg, &st, 30000, 2500, 2500, 1000, 50);
    uint16_t d3 = pid_step(&cfg, &st, 30000, 36000, 2500, 1000, 50);
    CHECK_EQ(d3, 0);
    /* the integral must stay bounded when the output saturates */
    pid_reset(&st);
    for (int i = 0; i < 2000; i++) pid_step(&cfg, &st, 30000, 28000, 2500, 300, 50);  /* 20 K below, capped at 300 */
    CHECK(st.i_um <= 300LL * 1000000LL);
    uint16_t back = pid_step(&cfg, &st, 30000, 30000 + 500, 2500, 300, 50);           /* 5 K above */
    CHECK(back < 300);                               /* no windup latch */
}

/* heater carrier: soft ramp around the measurement hole and the optional period spread (acoustic noise) */
static void test_carrier_ramp(void)
{
    const uint32_t W = 46900, R = 2000;
    CHECK_EQ(carrier_ramp_q15(0, W, R), 0);                      /* starts and ends without a step */
    CHECK_EQ(carrier_ramp_q15(W - 1u, W, R), carrier_ramp_q15(1, W, R));
    CHECK_EQ(carrier_ramp_q15(W, W, R), 0);                      /* nothing in the hole, whatever the phase */
    CHECK_EQ(carrier_ramp_q15(W + 1000u, W, R), 0);
    CHECK_EQ(carrier_ramp_q15(0xFFFFFFFFu, W, R), 0);
    CHECK_EQ(carrier_ramp_q15(R, W, R), CARRIER_Q15_ONE);
    CHECK_EQ(carrier_ramp_q15(W / 2u, W, R), CARRIER_Q15_ONE);
    CHECK_EQ(carrier_ramp_q15(W - R, W, R), CARRIER_Q15_ONE);
    CHECK_NEAR(carrier_ramp_q15(R / 2u, W, R), CARRIER_Q15_ONE / 2u, 2);
    uint32_t prev = 0; uint64_t sum = 0;
    for (uint32_t p = 0; p < W; p++) {
        const uint32_t q = carrier_ramp_q15(p, W, R);
        CHECK(q <= CARRIER_Q15_ONE);
        if (p <= R) CHECK(q >= prev && q - prev < 40u);          /* monotonic, no jumps */
        if (p >= W - R && p > W - R) CHECK(q <= prev);
        prev = q; sum += q;
    }
    CHECK_NEAR((int32_t)(sum / CARRIER_Q15_ONE), (int32_t)(W - R), 2);   /* both ramps together cost exactly one ramp length */
    CHECK_EQ(carrier_ramp_q15(0, W, 0), CARRIER_Q15_ONE);        /* ramp 0 = the old hard edges */
    CHECK_EQ(carrier_ramp_q15(W - 1u, W, 0), CARRIER_Q15_ONE);
    CHECK_EQ(carrier_ramp_q15(W, W, 0), 0);
    CHECK_EQ(carrier_ramp_q15(500, 1000, 2000), 5120);           /* window shorter than two ramps: peaks at smoothstep(1/4) */
}

static void test_carrier_compare(void)
{
    CHECK_EQ(carrier_compare(4800, 0, CARRIER_Q15_ONE), 0);
    CHECK_EQ(carrier_compare(4800, 1000, CARRIER_Q15_ONE), 4800);
    CHECK_NEAR(carrier_compare(4800, 500, CARRIER_Q15_ONE), 2400, 1);
    CHECK_NEAR(carrier_compare(4800, 500, CARRIER_Q15_ONE / 2u), 1200, 1);
    CHECK_EQ(carrier_compare(4800, 500, 0), 0);
    for (uint32_t pm = 0; pm <= 1000; pm += 50)                  /* 20 kHz: half the period gives the same duty */
        CHECK_NEAR(2 * carrier_compare(2400, pm, CARRIER_Q15_ONE), carrier_compare(4800, pm, CARRIER_Q15_ONE), 2);
    CHECK_EQ(carrier_compare(5400, 65535, 65535), 5400);         /* clamped: never above the period */
}

static void test_carrier_spread(void)
{
    uint16_t rng = 1;
    uint64_t sum = 0; uint32_t lo = UINT32_MAX, hi = 0;
    for (int i = 0; i < 65535; i++) {
        const uint16_t p = carrier_period(&rng, 4800);
        CHECK(rng != 0);                                         /* the generator never gets stuck */
        sum += p; if (p < lo) lo = p; if (p > hi) hi = p;
    }
    CHECK_EQ(lo, 4800 - 512); CHECK_EQ(hi, 4800 + 511);          /* 9.0 .. 11.2 kHz */
    CHECK_NEAR((int32_t)(sum / 65535u), 4800, 2);                /* same mean switching rate (= the same loss in Q2) */
    rng = 0; (void)carrier_period(&rng, 4800); CHECK(rng != 0);
}

int main(void)
{
    RUN(test_crc); RUN(test_ringbuf); RUN(test_fixed); RUN(test_filter);
    RUN(test_printf); RUN(test_sched); RUN(test_pid); RUN(test_pid_limits);
    RUN(test_carrier_ramp); RUN(test_carrier_compare); RUN(test_carrier_spread);
    TEST_DONE();
}
