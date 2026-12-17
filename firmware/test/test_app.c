/* Application-layer tests. The heater driver is compiled in here with HEATER_ENABLED=1. */
#undef HEATER_ENABLED
#define HEATER_ENABLED 1
#include "../src/drv/heater.c"
#include "test.h"
#include "../src/app/control.h"
#include "../src/app/safety.h"
#include "../src/app/power_mgr.h"
#include "../src/app/supervisor.h"
#include "../src/drv/tc_sensor.h"
#include "../src/svc/fault.h"
#include "../src/svc/settings.h"
#include "../src/bsp/adc.h"
#include "../src/bsp/clock.h"
#include "../src/sim/sim_core.h"
#include "../src/sim/sim_hw.h"

/* ---- helpers -------------------------------------------------------------------------------------- */
/* a burst as the ADC sees it: the pin voltage against the actual VDD (= the ADC reference), NTC at 25 C, VREFINT 1.2 V */
static adc_burst_t make_burst(int32_t emf_nv, uint16_t vdd_mv)
{
    adc_burst_t b = { 0 };
    int64_t pin_uv = (int64_t)emf_nv * AMP_GAIN_MILLI / 1000000;           /* nV * gain / 1000 = uV, gain in milli */
    int64_t raw = pin_uv * 4095 / ((int64_t)vdd_mv * 1000);
    if (raw < 0) raw = 0;
    if (raw > 4095) raw = 4095;
    for (int i = 0; i < ADC_BURST_N; i++) b.v[i] = (uint16_t)raw;
    b.vref = (uint16_t)(1200LL * 4095 / vdd_mv);
    b.ntc = 2048;                                                          /* 25.00 C */
    return b;
}

static uint16_t sense12(uint32_t mv) { return (uint16_t)((uint64_t)mv * 15 * 4095 / (135ull * VDD_NOMINAL_MV)); }

static void ctl_setup(void)
{
    sim_gpio_reset();
    fault_init();
    heater_init();
    control_init();
    heater_q3(true);                                       /* the series switch is on (not yet settled: no VH checks) */
    sim_time_set_us(1000000);
}

/* ---- measurement chain ---------------------------------------------------------------------------- */
static void test_measurement(void)
{
    ctl_setup();
    control_set_cj_cdeg(2500);
    tip_profile_t tip; tip_default_weller_rt(&tip);
    control_set_tip(&tip);
    meas_t m;
    for (int T = 100; T <= 450; T += 50) {
        int32_t emf_meas = tip_emf_from_temp(&tip, T * 100) - tip_emf_from_temp(&tip, 2500);
        adc_burst_t b = make_burst(emf_meas, VDD_NOMINAL_MV);
        control_on_burst(&b);
        meas_read(&m);
        CHECK(m.valid);
        CHECK_NEAR(m.temp_cdeg, T * 100, 40);              /* within 0.4 K */
        CHECK_NEAR(m.vdda_mv, VDD_NOMINAL_MV, 5);
        CHECK_EQ(m.mcu_temp_cdeg, 2500);                   /* board temperature from the NTC */
    }
    /* the ADC reference is VDD itself: a 2 % lower rail reads 2 % high (the gain calibration absorbs the static part) */
    int32_t emf = tip_emf_from_temp(&tip, 30000) - tip_emf_from_temp(&tip, 2500);
    adc_burst_t b = make_burst(emf, 3250);
    control_on_burst(&b); meas_read(&m);
    CHECK(m.valid);
    CHECK_NEAR(m.temp_cdeg, 30000, 30000 * 3 / 100);
    CHECK_NEAR(m.vdda_mv, 3250, 5);
    /* over-range, a bad supply and an open NTC make the sample invalid */
    b = make_burst(9000000, VDD_NOMINAL_MV); control_on_burst(&b); meas_read(&m);
    CHECK(!m.valid); CHECK(m.tc_flags & TCF_OVERRANGE);
    b = make_burst(emf, 2800); control_on_burst(&b); meas_read(&m);
    CHECK(!m.valid);
    b = make_burst(emf, VDD_NOMINAL_MV); b.ntc = 4095; control_on_burst(&b); meas_read(&m);
    CHECK(!m.valid); CHECK(m.tc_flags & TCF_CJ_BAD);
    b = make_burst(emf, VDD_NOMINAL_MV); b.vh = sense12(12000); b.out = sense12(300); control_on_burst(&b); meas_read(&m);
    CHECK(m.valid); CHECK_NEAR(m.vh_mv, 12000, 20); CHECK_NEAR(m.out_mv, 300, 20);
    CHECK(control_frames() >= 10);
    CHECK_EQ(m.seq & 1u, 0);                               /* seqlock: even = consistent */
}

/* closed loop against a thermal plant, one control frame per 50 ms */
static void test_closed_loop(void)
{
    ctl_setup();
    tip_profile_t tip; tip_default_weller_rt(&tip);
    control_set_tip(&tip); control_set_cj_cdeg(2500);
    heater_set_interlocks(IL_ALL);
    control_set_duty_cap_pm(900);
    control_set_setpoint_cdeg(30000);
    control_set_mode(CTRL_REGULATE);
    double T = 25.0, C = 0.5, k = 0.05, P = 27.0, maxT = 0;
    int reached = -1;
    meas_t m;
    for (int i = 0; i < 20 * 90; i++) {
        int32_t emf = tip_emf_from_temp(&tip, (int32_t)(T * 100)) - tip_emf_from_temp(&tip, 2500);
        adc_burst_t b = make_burst(emf, VDD_NOMINAL_MV);
        control_on_burst(&b);
        meas_read(&m);
        double duty = heater_last_duty_pm();
        T += (P * duty / 1000.0 - k * (T - 25.0)) / C * 0.05;
        if (T > maxT) maxT = T;
        if (reached < 0 && T >= 297) reached = i * 50;
        CHECK(duty <= 900);                                /* the cap is never exceeded */
    }
    CHECK(reached > 0 && reached < 25000);
    CHECK(maxT < 315.0);
    CHECK_NEAR(T, 300.0, 3.0);
    CHECK(heater_is_on());
    /* an invalid sample forces the heater off immediately */
    adc_burst_t bad = make_burst(9000000, VDD_NOMINAL_MV);
    control_on_burst(&bad);
    CHECK(!heater_is_on()); CHECK(!sim_heater_pin_timer());
    /* a fault keeps it off even after good samples return */
    fault_raise(FAULT_E01_OVERTEMP);
    heater_set_interlocks((uint8_t)(IL_ALL & ~IL_NOFAULT));
    int32_t emf = tip_emf_from_temp(&tip, 20000) - tip_emf_from_temp(&tip, 2500);
    adc_burst_t ok = make_burst(emf, VDD_NOMINAL_MV);
    for (int i = 0; i < 20; i++) control_on_burst(&ok);
    CHECK(!heater_is_on());
}

static void test_control_modes(void)
{
    ctl_setup();
    tip_profile_t tip; tip_default_weller_rt(&tip);
    control_set_tip(&tip); control_set_cj_cdeg(2500);
    heater_set_interlocks(IL_ALL);
    control_set_duty_cap_pm(500);
    int32_t emf = tip_emf_from_temp(&tip, 10000) - tip_emf_from_temp(&tip, 2500);
    adc_burst_t b = make_burst(emf, VDD_NOMINAL_MV);
    control_set_mode(CTRL_OFF);
    control_on_burst(&b);
    CHECK(!heater_is_on());
    control_set_mode(CTRL_VERIFY);
    control_on_burst(&b);
    CHECK_NEAR(heater_last_duty_pm(), CTRL_VERIFY_DUTY_PM, 5);
    control_set_duty_cap_pm(100);
    control_on_burst(&b);
    CHECK(heater_last_duty_pm() <= 100);                   /* the cap also limits the verify pulse */
    control_set_mode(CTRL_MANUAL); control_set_manual_duty_pm(80);
    control_on_burst(&b);
    CHECK_NEAR(heater_last_duty_pm(), 80, 2);
    control_set_manual_duty_pm(900);
    control_on_burst(&b);
    CHECK(heater_last_duty_pm() <= 100);
}

/* v2: Q3 gates the heater; a stuck FET (OUT high in the hole) opens Q3 and latches E09; a VH collapse while heating is E05 */
static void test_control_q3_and_supply(void)
{
    ctl_setup();
    tip_profile_t tip; tip_default_weller_rt(&tip);
    control_set_tip(&tip); control_set_cj_cdeg(2500);
    heater_set_interlocks(IL_ALL);
    control_set_duty_cap_pm(500);
    control_set_mode(CTRL_MANUAL); control_set_manual_duty_pm(300);
    int32_t emf = tip_emf_from_temp(&tip, 10000) - tip_emf_from_temp(&tip, 2500);
    adc_burst_t b = make_burst(emf, VDD_NOMINAL_MV);
    b.vh = sense12(12000);
    control_on_burst(&b);
    CHECK(heater_is_on());
    CHECK_EQ(sim_heater_carrier_pm(), heater_duty_to_carrier_pm(heater_timing(), 300));
    heater_q3(false);                                      /* opening Q3 takes the PWM with it */
    CHECK(!heater_is_on()); CHECK(!sim_heater_pin_timer()); CHECK(!sim_q3());
    control_on_burst(&b);
    CHECK(!heater_is_on());                                /* ... and keeps it off */

    /* stuck FET: two frames with OUT at VH in the hole */
    heater_q3(true);
    for (int i = 0; i < (int)Q3_SETTLE_MS + 5; i++) heater_tick_1ms();
    b.out = sense12(11900);
    control_on_burst(&b);
    CHECK(!(fault_latched_mask() & (1u << FAULT_E09_FET)));
    control_on_burst(&b);
    CHECK(fault_latched_mask() & (1u << FAULT_E09_FET));
    CHECK(!sim_q3()); CHECK(!heater_is_on());
    CHECK(fault_any_blocking());

    /* OUT a little above zero (the sense RC still discharging) is fine */
    ctl_setup(); control_set_tip(&tip); heater_set_interlocks(IL_ALL); control_set_duty_cap_pm(500);
    control_set_mode(CTRL_MANUAL); control_set_manual_duty_pm(300);
    for (int i = 0; i < (int)Q3_SETTLE_MS + 5; i++) heater_tick_1ms();
    b.out = sense12(2500);
    for (int i = 0; i < 20; i++) control_on_burst(&b);
    CHECK(!fault_any_blocking()); CHECK(heater_is_on());

    /* the source folds back: VH below 70 % of the contract while heating -> heater off, E05 */
    control_set_supply_mv(12000);
    b.out = 0; b.vh = sense12(7000);
    control_on_burst(&b);
    CHECK(!heater_is_on());                                /* E05 itself is raised by the power manager (test_power_collapse) */
    b.vh = sense12(12000);
    control_on_burst(&b);
    CHECK(heater_is_on());                                 /* not latched here: the power manager decides */
}

/* ---- safety ----------------------------------------------------------------------------------------- */
static safety_in_t sin_ok(void)
{
    safety_in_t s = { .temp_cdeg = 20000, .raw16 = 30000, .tc_flags = 0, .sample_valid = true, .vdda_mv = 3310,
                      .duty_pm = 300, .heating = true, .setpoint_cdeg = 20000, .tip_tmax_cdeg = 45000,
                      .vh_mv = 12000, .out_mv = 0, .q3_settled = true };
    return s;
}

static void ramp_to(safety_in_t *s, int32_t target)
{
    while (s->temp_cdeg != target) {                       /* at most 10 K per frame: physically plausible */
        int32_t d = target - s->temp_cdeg;
        s->temp_cdeg += d > 1000 ? 1000 : (d < -1000 ? -1000 : d);
        safety_fast(s);
    }
}

static void test_safety_overtemp(void)
{
    fault_init(); safety_reset();
    CHECK_EQ(safety_t_cut_cdeg(45000), 49000);
    CHECK_EQ(safety_t_cut_cdeg(48000), 50000);             /* hard ceiling 500 C */
    safety_in_t s = sin_ok();
    CHECK(!safety_fast(&s));
    ramp_to(&s, 48900);
    CHECK(!fault_any_blocking());
    s.temp_cdeg = 49500;                                   /* just above the cut: needs 1 s */
    for (int i = 0; i < 19; i++) CHECK(!safety_fast(&s));
    CHECK(safety_fast(&s));                                /* 20th frame = 1 s */
    CHECK(fault_latched_mask() & (1u << FAULT_E01_OVERTEMP));

    fault_init(); safety_reset();
    s = sin_ok(); ramp_to(&s, 49900);
    s.temp_cdeg = 52100;                                   /* +30 K over the cut: immediate */
    CHECK(safety_fast(&s));
    CHECK(fault_latched_mask() & (1u << FAULT_E01_OVERTEMP));

    fault_init(); safety_reset();
    s = sin_ok(); ramp_to(&s, 48900);
    s.temp_cdeg = 49500;
    for (int i = 0; i < 10; i++) safety_fast(&s);
    ramp_to(&s, 30000);                                    /* back below the cut: the timer restarts */
    for (int i = 0; i < 40; i++) safety_fast(&s);
    ramp_to(&s, 48900);
    s.temp_cdeg = 49500;
    for (int i = 0; i < 19; i++) CHECK(!safety_fast(&s));
    CHECK(!fault_any_blocking());
}

/* E01 protects the heater: with the heater idle a floating/absurd reading (no tip plugged in) must not latch it. Found on
 * hardware 2026-11-17: the open OPA376 input drifted high once after boot and raised E01 with the heater disabled. */
static void test_safety_overtemp_idle(void)
{
    fault_init(); safety_reset();
    safety_in_t s = sin_ok();
    s.heating = false; s.duty_pm = 0;
    s.temp_cdeg = 52100;                                   /* far above the cut, heater never active */
    for (int i = 0; i < 100; i++) CHECK(!safety_fast(&s));
    CHECK(!(fault_active_mask() & (1u << FAULT_E01_OVERTEMP)));

    s.heating = true; s.duty_pm = 300;                     /* the moment the heater is allowed the cut applies */
    CHECK(safety_fast(&s));
    CHECK(fault_latched_mask() & (1u << FAULT_E01_OVERTEMP));

    fault_init(); safety_reset();                          /* just after heating stopped: still watched for 10 s */
    s = sin_ok(); ramp_to(&s, 40000);
    s.heating = false; s.duty_pm = 0; s.temp_cdeg = 52100;
    CHECK(safety_fast(&s));
    CHECK(fault_latched_mask() & (1u << FAULT_E01_OVERTEMP));

    fault_init(); safety_reset();                          /* ... but not after the grace time */
    s = sin_ok(); safety_fast(&s);
    s.heating = false; s.duty_pm = 0;
    for (int i = 0; i < 210; i++) safety_fast(&s);         /* 10.5 s idle at a normal temperature */
    s.temp_cdeg = 52100;
    for (int i = 0; i < 40; i++) CHECK(!safety_fast(&s));
    CHECK(!(fault_active_mask() & (1u << FAULT_E01_OVERTEMP)));
}

static void test_safety_sensor(void)
{
    fault_init(); safety_reset();
    safety_in_t s = sin_ok();
    /* gradual climb into over-range -> E04 */
    s.raw16 = 60000; safety_fast(&s);
    s.raw16 = 64000; s.tc_flags = TCF_OVERRANGE; s.sample_valid = false;
    safety_fast(&s); safety_fast(&s);
    CHECK(!(fault_active_mask() & (1u << FAULT_E04_OVERRANGE)));
    CHECK(safety_fast(&s));                                /* third frame */
    CHECK(fault_latched_mask() & (1u << FAULT_E04_OVERRANGE));

    /* a jump into over-range (lost tip) -> E02, which clears by itself */
    fault_init(); safety_reset();
    s = sin_ok(); s.raw16 = 20000; safety_fast(&s);
    s.raw16 = 65000; s.tc_flags = TCF_OVERRANGE; s.sample_valid = false;
    for (int i = 0; i < 3; i++) safety_fast(&s);
    CHECK(fault_active_mask() & (1u << FAULT_E02_SENSOR));
    CHECK(!(fault_latched_mask() & (1u << FAULT_E02_SENSOR)));
    s = sin_ok();
    for (int i = 0; i < 39; i++) safety_fast(&s);
    CHECK(fault_active_mask() & (1u << FAULT_E02_SENSOR));  /* 2 s of valid samples needed */
    safety_fast(&s); safety_fast(&s);
    CHECK(!(fault_active_mask() & (1u << FAULT_E02_SENSOR)));

    /* an implausible step between valid frames */
    fault_init(); safety_reset();
    s = sin_ok(); safety_fast(&s);
    s.temp_cdeg = 45000; safety_fast(&s);                  /* +250 K in one frame */
    CHECK(fault_active_mask() & (1u << FAULT_E02_SENSOR));

    /* no valid sample for 1 s while heating */
    fault_init(); safety_reset();
    s = sin_ok(); s.sample_valid = false;
    for (int i = 0; i < 19; i++) safety_fast(&s);
    CHECK(!(fault_active_mask() & (1u << FAULT_E02_SENSOR)));
    safety_fast(&s);
    CHECK(fault_active_mask() & (1u << FAULT_E02_SENSOR));

    /* nothing is raised while the heater is not in use */
    fault_init(); safety_reset();
    s = sin_ok(); s.heating = false; s.sample_valid = false; s.tc_flags = TCF_OVERRANGE;
    for (int i = 0; i < 100; i++) safety_fast(&s);
    CHECK(!fault_any_blocking());
}

static void test_safety_noheat_vdda(void)
{
    fault_init(); safety_reset();
    safety_in_t s = sin_ok();
    s.temp_cdeg = 5000; s.setpoint_cdeg = 30000; s.duty_pm = 500;       /* flat at 50 C with 50 % duty */
    for (int i = 0; i < 99; i++) safety_fast(&s);
    CHECK(!fault_any_blocking());
    CHECK(safety_fast(&s));                                              /* 100 frames = 5 s */
    CHECK(fault_latched_mask() & (1u << FAULT_E03_NOHEAT));
    /* a rising temperature restarts the window */
    fault_init(); safety_reset();
    s.temp_cdeg = 5000;
    for (int i = 0; i < 300; i++) { s.temp_cdeg += 5; safety_fast(&s); }       /* +3 K per 10 frames... = 0.05 K/frame */
    CHECK(!fault_any_blocking());
    /* at the setpoint a high duty is normal */
    fault_init(); safety_reset();
    s = sin_ok(); s.temp_cdeg = 29800; s.setpoint_cdeg = 30000; s.duty_pm = 700;
    for (int i = 0; i < 400; i++) safety_fast(&s);
    CHECK(!fault_any_blocking());
    /* VDDA */
    fault_init(); safety_reset();
    s = sin_ok(); s.vdda_mv = 2900;
    for (int i = 0; i < 19; i++) safety_fast(&s);
    CHECK(!(fault_active_mask() & (1u << FAULT_E06_VDDA)));
    safety_fast(&s);
    CHECK(fault_active_mask() & (1u << FAULT_E06_VDDA));
    s.vdda_mv = 3300;
    for (int i = 0; i < 21; i++) safety_fast(&s);
    CHECK(!(fault_active_mask() & (1u << FAULT_E06_VDDA)));                  /* auto-clears */
}

static void test_safety_slow(void)
{
    fault_init(); safety_reset();
    heater_init();
    safety_slow(0, 3000, 10, true);
    safety_slow(130, 3000, 10, true);                      /* same frame counter for > 120 ms */
    CHECK(fault_latched_mask() & (1u << FAULT_E08_CONTROL));
    fault_init();
    safety_slow(1000, 3000, 11, true);
    safety_slow(1050, 3000, 12, true);
    CHECK(!fault_any_blocking());
    safety_slow(1100, 9000, 12, true);                     /* 90 C inside the MCU */
    CHECK(fault_active_mask() & (1u << FAULT_E07_MCUHOT));
    safety_slow(1150, 7000, 13, true);
    CHECK(!(fault_active_mask() & (1u << FAULT_E07_MCUHOT)));
}

/* ---- power manager (with the fake PD charger) ----------------------------------------------------------- */
static uint32_t g_pm_t;
static void pm_run(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        g_pm_t++;
        sim_time_set_us((uint64_t)g_pm_t * 1000u);
        sim_pd_step_ms(g_pm_t);
        power_pd_task(g_pm_t);
        if (g_pm_t % 20u == 0) power_step(g_pm_t);
    }
}

static const uint16_t PDO_MV[] = { 5000, 9000, 12000, 15000, 20000 }, PDO_MA[] = { 3000, 3000, 3000, 3000, 2250 };

static void pm_setup(uint8_t target, uint8_t n_pdo)
{
    g_pm_t = 5000;
    sim_time_set_us((uint64_t)g_pm_t * 1000u);
    sim_pd_reset(); sim_gpio_reset(); fault_init(); heater_init(); power_init();
    power_set_target(target);
    if (n_pdo) sim_pd_plug(PDO_MV, PDO_MA, n_pdo);
    power_start(g_pm_t);
}

static void test_power_good_path(void)
{
    pm_setup(9, 5);
    pm_run(100);
    CHECK_EQ(power_status()->state, PM_REQUEST);
    CHECK(!power_heat_ok(g_pm_t));
    pm_run(400);
    CHECK_EQ(power_status()->state, PM_GOOD);
    CHECK_EQ(power_status()->contract_mv, 9000); CHECK_EQ(power_status()->contract_ma, 3000);
    CHECK_EQ(power_status()->level_v, 9);
    CHECK_EQ(power_status()->src_max_mv, 20000);
    CHECK(!power_status()->degraded);
    CHECK(!power_heat_ok(g_pm_t));                         /* 300 ms of a stable contract are required */
    pm_run(400);
    CHECK(power_heat_ok(g_pm_t));
    CHECK_EQ(sim_pd.vbus_mv, 9000);
}

static void test_power_user_change(void)
{
    pm_setup(9, 5);
    pm_run(1000);
    CHECK_EQ(power_status()->level_v, 9);
    power_set_target(12);
    pm_run(40);
    CHECK(!power_heat_ok(g_pm_t));                         /* the voltage moves: no heating */
    pm_run(600);
    CHECK_EQ(power_status()->state, PM_GOOD);
    CHECK_EQ(power_status()->level_v, 12); CHECK_EQ(sim_pd.vbus_mv, 12000);
    power_set_target(20);                                  /* never above what the build allows */
    pm_run(600);
    CHECK(power_status()->target_v <= 12); CHECK(sim_pd.vbus_mv <= 12000);
    /* a charger that offers only 9 V at most: degraded, but heating at 9 V */
    pm_setup(12, 2);
    pm_run(1000);
    CHECK_EQ(power_status()->state, PM_GOOD);
    CHECK_EQ(power_status()->level_v, 9); CHECK(power_status()->degraded);
}

static void test_power_no_pd(void)
{
    /* plain 5 V source: no contract, LOW_5V within the negotiation time, no heating */
    pm_setup(9, 0);
    sim_pd_plug_plain5v();
    pm_run(4500);
    CHECK_EQ(power_status()->state, PM_LOW_5V);
    CHECK(!power_heat_ok(g_pm_t));
    CHECK_EQ(power_status()->contract_mv, 0);
    /* a PD source with 5 V only */
    pm_setup(9, 1);
    pm_run(1500);
    CHECK_EQ(power_status()->state, PM_LOW_5V);
    CHECK(!power_heat_ok(g_pm_t));
    /* capabilities that arrive late (after the fallback) are still used */
    pm_setup(9, 0);
    sim_pd_plug_plain5v();
    pm_run(4500);
    CHECK_EQ(power_status()->state, PM_LOW_5V);
    sim_pd.pd_capable = true; sim_pd.n_pdo = 3;
    for (int i = 0; i < 3; i++) { sim_pd.pdo[i].mv = PDO_MV[i]; sim_pd.pdo[i].ma = PDO_MA[i]; }
    sim_pd_send_caps();
    pm_run(800);
    CHECK_EQ(power_status()->state, PM_GOOD); CHECK_EQ(power_status()->level_v, 9);
}

static void test_power_collapse(void)
{
    pm_setup(9, 5);
    pm_run(1000);
    CHECK_EQ(power_status()->state, PM_GOOD);
    heater_q3(true); heater_set_interlocks(IL_ALL);
    power_vh_lost_isr();                                   /* control ISR: VH collapsed, heater off at once */
    CHECK(!heater_is_on());
    CHECK(fault_active_mask() & (1u << FAULT_E05_POWER));
    pm_run(40);
    CHECK_EQ(power_status()->state, PM_LOST);
    CHECK(power_take_collapse_at_lowest());                /* at 9 V: the duty cap must be reduced */
    CHECK(!power_take_collapse_at_lowest());
    pm_run(800);
    CHECK_EQ(power_status()->state, PM_GOOD);              /* the contract is still there: good again */
    CHECK(!(fault_active_mask() & (1u << FAULT_E05_POWER)));
    /* three collapses latch E05 */
    for (int i = 0; i < 2; i++) { power_vh_lost_isr(); pm_run(1000); }
    CHECK(fault_latched_mask() & (1u << FAULT_E05_POWER));

    /* at 12 V: after the retries the power manager steps down to the next PDO >= 9 V */
    pm_setup(12, 5);
    pm_run(1000);
    CHECK_EQ(power_status()->level_v, 12);
    for (int i = 0; i < 3; i++) { power_vh_lost_isr(); pm_run(1000); }
    pm_run(1000);
    CHECK_EQ(power_status()->state, PM_GOOD);
    CHECK_EQ(power_status()->level_v, 9); CHECK(power_status()->degraded);
    CHECK_EQ(sim_pd.vbus_mv, 9000);
    /* and at 9 V there is no lower step: LOW_5V, heating disabled until a retry */
    for (int i = 0; i < 3; i++) { power_vh_lost_isr(); pm_run(1000); }
    pm_run(1000);
    CHECK_EQ(power_status()->state, PM_LOW_5V);
    power_retry(g_pm_t);
    pm_run(1000);
    CHECK_EQ(power_status()->state, PM_GOOD); CHECK_EQ(power_status()->level_v, 12);
}

static void test_power_contract_lost(void)
{
    pm_setup(12, 5);
    pm_run(1000);
    CHECK(power_heat_ok(g_pm_t));
    sim_pd_send_soft_reset();                              /* the source restarts the protocol */
    pm_run(30);
    CHECK(!power_heat_ok(g_pm_t));
    CHECK(power_status()->state != PM_GOOD);
    pm_run(1500);
    CHECK_EQ(power_status()->state, PM_GOOD); CHECK(power_heat_ok(g_pm_t));
    CHECK(!(fault_active_mask() & (1u << FAULT_E05_POWER)));  /* a renegotiation is not a power fault */
}

/* ---- supervisor ----------------------------------------------------------------------------------------- */
static uint8_t g_ee[256];
static int g_busy;
static bool fk_read(uint16_t o, uint8_t *d, uint16_t l) { memcpy(d, g_ee + o, l); return true; }
static bool fk_write(uint16_t o, const uint8_t *s, uint8_t l) { memcpy(g_ee + o, s, l); g_busy = 1; return true; }
static bool fk_busy(void) { if (g_busy) { g_busy--; return true; } return false; }
static bool fk_ok(void) { return true; }
static const store_ops_t FK = { fk_read, fk_write, fk_busy, fk_ok };

static sup_env_t env;
static uint32_t frame_acc;

static void sup_setup(void)
{
    sim_gpio_reset(); fault_init(); heater_init(); control_init(); power_init(); sup_init();
    memset(g_ee, 0xFF, sizeof g_ee);
    settings_init(&FK); (void)settings_load();
    memset(&env, 0, sizeof env);
    env.meas.vdda_mv = 3310; env.meas.valid = 1; env.meas.frame = 1; env.meas.vh_mv = 9000;
    env.meas.temp_cdeg = env.meas.temp_disp_cdeg = 2500; env.meas.cj_cdeg = 2500; env.meas.mcu_temp_cdeg = 3000;
    env.pd.state = PM_WAIT_PG; env.pd.level_v = 9; env.pd.contract_mv = 9000; env.pd.contract_ma = 3000;
    env.pd.pg_good = false; env.pd_heat_ok = true;
    env.auto_heat_allowed = true;
    env.now_ms = 100000;
    frame_acc = 0;
    cmd_init();
}

static void sup_run(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 20) {
        env.now_ms += 20;
        frame_acc += 20;
        if (frame_acc >= 50) { frame_acc -= 50; env.meas.frame++; }
        sim_time_set_us((uint64_t)env.now_ms * 1000u);
        for (int k = 0; k < 20; k++) heater_tick_1ms();
        sup_step(&env);
    }
}

static void make_tip_ready(void)
{
    settings_t s = *settings_get(); s.tip_index = TIP_INDEX_WELLER; settings_update(&s, env.now_ms);
    cal_t c; cal_default(&c); cal_set_zero(&c, 0); c.flags |= CAL_F_GAIN; cal_store(&c);
}

static void boot_to_off(void)
{
    sup_run(1100);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);
    env.pd.state = PM_GOOD; env.pd.pg_good = true;
    sup_run(100);
    CHECK_EQ(sup_view()->state, SUP_OFF);
}

static void test_sup_boot_and_gate(void)
{
    sup_setup();
    sup_run(500);
    CHECK_EQ(sup_view()->state, SUP_BOOT);
    sup_run(700);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);              /* after the splash hold */
    env.pd.state = PM_REQUEST;
    sup_run(100);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);
    env.pd.state = PM_GOOD;
    sup_run(60);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(!sup_view()->tip_ready);
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_OFF);                  /* first run: tip not calibrated */
    CHECK_EQ(sup_take_refusal(), REFUSE_TIP_NOT_READY);
    CHECK(!(heater_interlocks() & IL_STATE));
    make_tip_ready();
    CHECK(settings_tip_ready());
    env.pd_heat_ok = false;
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_take_refusal(), REFUSE_PD);               /* no power good */
    env.pd_heat_ok = true;
    env.meas.valid = 0;
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_take_refusal(), REFUSE_SENSOR);
    CHECK(sup_view()->no_tip);
    env.meas.valid = 1;
    env.display_failed_ms = env.now_ms - 11000;
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_take_refusal(), REFUSE_DISPLAY);          /* display dead for > 10 s */
    env.display_failed_ms = 0;
    CHECK(!sim_q3());                                      /* Q3 stays open until heating is wanted */
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    CHECK(sim_q3());
    CHECK_EQ(heater_interlocks(), IL_ALL & ~IL_VH);        /* VH must settle first (Q3 ramps the bank) */
    sup_run(60);
    CHECK_EQ(heater_interlocks(), IL_ALL);
    CHECK(sup_view()->verifying);
    env.meas.vh_mv = 6000; sup_run(20);                    /* VH out of range: the PWM interlock drops */
    CHECK(!(heater_interlocks() & IL_VH));
    env.meas.vh_mv = 9000; sup_run(20);
    CHECK(heater_interlocks() & IL_VH);
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);           /* off: Q3 opens */
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(!sim_q3());
}

static void test_sup_verify(void)
{
    sup_setup(); make_tip_ready(); boot_to_off();
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    CHECK_EQ(control_mode(), CTRL_VERIFY);
    /* the temperature rises by 3 K within a second: verified */
    for (int i = 0; i < 40; i++) { env.meas.temp_cdeg += 9; sup_run(20); }
    sup_run(300);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    CHECK(!sup_view()->verifying);
    CHECK_EQ(control_mode(), CTRL_REGULATE);

    /* a tip that does not heat: NO TIP and back to OFF */
    sup_setup(); make_tip_ready(); boot_to_off();
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    sup_run(1600);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(sup_view()->no_tip);
    CHECK_EQ(control_mode(), CTRL_OFF);
    CHECK(!heater_is_on());
}

static void to_heat(void)
{
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    for (int i = 0; i < 60; i++) { env.meas.temp_cdeg += 9; env.meas.temp_disp_cdeg = env.meas.temp_cdeg; sup_run(20); }
    sup_run(400);
}

static void test_sup_ready_band_standby(void)
{
    sup_setup(); make_tip_ready(); boot_to_off(); to_heat();
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    CHECK_EQ(sup_view()->setpoint_c, 300);
    env.meas.temp_cdeg = env.meas.temp_disp_cdeg = 29800;
    sup_run(1500);
    CHECK_EQ(sup_view()->state, SUP_HEAT);                 /* needs 2 s inside the band */
    sup_run(900);
    CHECK_EQ(sup_view()->state, SUP_REG);
    env.meas.temp_cdeg = env.meas.temp_disp_cdeg = 27000;   /* 30 K low */
    sup_run(300);
    CHECK_EQ(sup_view()->state, SUP_REG);
    sup_run(400);
    CHECK_EQ(sup_view()->state, SUP_HEAT);

    /* manual standby and wake */
    cmd_push(CMD_STANDBY_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_STBY);
    CHECK_EQ(sup_view()->setpoint_c, 150);                 /* standby temperature */
    cmd_push(CMD_ACTIVITY, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    CHECK_EQ(sup_view()->setpoint_c, 300);

    /* idle timeout: standby after 5 min, auto-off after 30 more */
    sup_run(299000);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    sup_run(3000);
    CHECK_EQ(sup_view()->state, SUP_STBY);
    CHECK(sup_view()->off_in_s > 1700);
    sup_run(30u * 60000u - 5000u);
    CHECK_EQ(sup_view()->state, SUP_STBY);
    sup_run(8000);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(sup_view()->blank_display);
    CHECK_EQ(control_mode(), CTRL_OFF);
    cmd_push(CMD_ACTIVITY, 0); sup_run(40);
    CHECK(!sup_view()->blank_display);
}

static void test_sup_setpoint_boost(void)
{
    sup_setup(); make_tip_ready(); boot_to_off(); to_heat();
    cmd_push(CMD_SET_SETPOINT, 900); sup_run(40);
    CHECK_EQ(sup_view()->user_setpoint_c, 400);            /* limited by MAX TEMP (default 400) */
    cmd_push(CMD_SET_SETPOINT, 100); sup_run(40);
    CHECK_EQ(sup_view()->user_setpoint_c, 150);
    cmd_push(CMD_SET_SETPOINT, 320); sup_run(40);
    CHECK_EQ(sup_view()->setpoint_c, 320);
    /* boost is off until boost_delta is set */
    cmd_push(CMD_BOOST_TOGGLE, 0); sup_run(40);
    CHECK(!sup_view()->boost);
    settings_t s = *settings_get(); s.boost_delta_c = 50; s.boost_s = 30; settings_update(&s, env.now_ms);
    cmd_push(CMD_BOOST_TOGGLE, 0); sup_run(40);
    CHECK(sup_view()->boost); CHECK_EQ(sup_view()->setpoint_c, 370);
    sup_run(31000);
    CHECK(!sup_view()->boost); CHECK_EQ(sup_view()->setpoint_c, 320);
}

static void test_sup_faults_and_power(void)
{
    sup_setup(); make_tip_ready(); boot_to_off(); to_heat();
    fault_raise(FAULT_E01_OVERTEMP);
    sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_FAULT);
    CHECK(!(heater_interlocks() & IL_NOFAULT));
    CHECK_EQ(control_mode(), CTRL_OFF);
    CHECK(!heater_is_on());
    fault_clear(FAULT_E01_OVERTEMP);
    sup_run(2500);
    CHECK_EQ(sup_view()->state, SUP_FAULT);                /* latched: needs an acknowledgement */
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    CHECK_EQ(sup_take_refusal(), REFUSE_FAULT);
    cmd_push(CMD_ACK_FAULT, 0); sup_run(60);
    CHECK_EQ(sup_view()->state, SUP_OFF);                  /* never resumes heating by itself */

    /* an auto-clearing fault leaves FAULT on its own, again to OFF */
    fault_raise(FAULT_E02_SENSOR); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_FAULT);
    fault_clear(FAULT_E02_SENSOR); sup_run(2100);
    CHECK_EQ(sup_view()->state, SUP_OFF);

    /* power lost while heating -> PD_WAIT, and OFF (not HEAT) when it returns */
    to_heat();
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    env.pd.state = PM_LOST; sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);
    CHECK(!heater_is_on());
    env.pd.state = PM_GOOD; sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_OFF);
}

static void test_sup_calibration(void)
{
    sup_setup(); boot_to_off();
    settings_t s = *settings_get(); s.tip_index = TIP_INDEX_WELLER; settings_update(&s, env.now_ms);
    /* zero calibration: 60 frames of a constant 5 uV offset */
    env.meas.emf_raw_nv = 5000;
    cmd_push(CMD_CAL_ZERO, 0); sup_run(20);
    CHECK_EQ(sup_view()->cal, CAL_ZERO_RUN);
    sup_run(3300);
    CHECK_EQ(sup_view()->cal, CAL_ZERO_DONE);
    CHECK_EQ(cal_get()->zero_nv, 5000); CHECK(cal_get()->flags & CAL_F_ZERO);
    CHECK(!settings_tip_ready());                          /* still needs a gain / measured point */
    cmd_push(CMD_CAL_POINT_CAPTURE, 0); sup_run(20);
    CHECK_EQ(sup_take_refusal(), REFUSE_NOT_STABLE);       /* only while regulating at a stable temperature */
    /* heat up, wait for READY, then capture a point */
    cal_t c = *cal_get(); c.flags |= CAL_F_GAIN; cal_store(&c);
    CHECK(settings_tip_ready());
    cmd_push(CMD_CAL_CANCEL, 0); sup_run(20);
    to_heat();
    env.meas.temp_cdeg = env.meas.temp_disp_cdeg = 29900; sup_run(2600);
    CHECK_EQ(sup_view()->state, SUP_REG);
    env.meas.emf_raw_nv = 4400000; env.meas.cj_cdeg = 2500;
    cmd_push(CMD_CAL_POINT_CAPTURE, 0); sup_run(20);
    CHECK_EQ(sup_view()->cal, CAL_POINT_RUN);
    sup_run(3300);
    CHECK_EQ(sup_view()->cal, CAL_POINT_READY);
    CHECK_NEAR(sup_view()->cal_temp_c, 299, 1);
    cmd_push(CMD_CAL_POINT_COMMIT, 305); sup_run(40);      /* the reference thermometer says 305 C */
    CHECK_EQ(sup_view()->cal, CAL_POINT_SAVED);
    const tip_profile_t *tp = tip_get();
    CHECK(tip_is_measured(tp)); CHECK_EQ(tp->n, 1); CHECK_EQ(tp->t_cdeg[0], 30500);
    CHECK_NEAR(tip_emf_from_temp(tp, 30500), (4400000LL - 5000) * 30500 / (30500 - 2500), 400);   /* zero offset removed, cold junction added back */
    CHECK_EQ(settings_get()->tip_index, TIP_INDEX_MEASURED);
    /* calibration reset */
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    cmd_push(CMD_CAL_RESET, 0); sup_run(40);
    CHECK(!settings_tip_ready()); CHECK_EQ(cal_get()->flags, 0);
}

static void test_sup_cap_and_auto_heat(void)
{
    CHECK_EQ(sup_duty_cap_pm(9000, 0, 3600, 20, 500, 938, 100), 888);      /* 20 W of a 22.5 W heater */
    CHECK_EQ(sup_duty_cap_pm(9000, 0, 0, 20, 500, 938, 100), 500);         /* unknown R: user duty cap */
    CHECK_EQ(sup_duty_cap_pm(9000, 0, 3600, 0, 600, 938, 100), 600);       /* no wattage limit set */
    CHECK_EQ(sup_duty_cap_pm(12000, 0, 3600, 60, 500, 938, 100), 938);    /* never above duty_max */
    CHECK_EQ(sup_duty_cap_pm(9000, 0, 0, 0, 400, 938, 75), 300);           /* adaptive back-off */
    /* v2 source-current cap: carrier <= I R / V, times the window share (938) */
    CHECK_EQ(sup_duty_cap_pm(12000, 3000, 2200, 0, 1000, 938, 100), 515);  /* 12 V / 2.2 ohm: carrier 550 */
    CHECK_EQ(sup_duty_cap_pm(9000, 3000, 2200, 0, 1000, 938, 100), 687);   /* 9 V: carrier 733 */
    CHECK_EQ(sup_duty_cap_pm(9000, 3000, 2200, 0, 400, 938, 100), 400);    /* the lower cap wins */
    CHECK_EQ(sup_duty_cap_pm(9000, 3000, 20000, 0, 1000, 938, 100), 938);  /* high R: no current limit */
    CHECK_EQ(sup_duty_cap_pm(9000, 0, 2200, 0, 1000, 938, 100), 938);      /* no contract current known: user cap only */
    /* Q3 / VH rules */
    CHECK(sup_q3_wanted(SUP_HEAT, true, false)); CHECK(sup_q3_wanted(SUP_STBY, true, false));
    CHECK(!sup_q3_wanted(SUP_OFF, true, false)); CHECK(!sup_q3_wanted(SUP_HEAT, false, false)); CHECK(!sup_q3_wanted(SUP_HEAT, true, true));
    CHECK(!sup_vh_ok(true, Q3_SETTLE_MS - 1, 9000, 9000)); CHECK(sup_vh_ok(true, Q3_SETTLE_MS, 9000, 9000));
    CHECK(!sup_vh_ok(false, 1000, 9000, 9000)); CHECK(!sup_vh_ok(true, 1000, 7100, 9000)); CHECK(!sup_vh_ok(true, 1000, 10400, 9000));
    CHECK(!sup_vh_ok(true, 1000, 9000, 0));

    /* AUTO HEAT starts after power-up only, never after an unexpected reset */
    sup_setup(); make_tip_ready();
    settings_t s = *settings_get(); s.flags |= SET_FLAG_AUTO_HEAT; settings_update(&s, env.now_ms);
    env.auto_heat_allowed = true; env.pd.state = PM_GOOD;
    sup_run(1300);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    sup_setup(); make_tip_ready();
    s = *settings_get(); s.flags |= SET_FLAG_AUTO_HEAT; settings_update(&s, env.now_ms);
    env.auto_heat_allowed = false; env.pd.state = PM_GOOD;
    sup_run(1300);
    CHECK_EQ(sup_view()->state, SUP_OFF);
}

/* solder-reference calibration: the uncalibrated 200 C cap is lifted to 300 C, only while the calibration screen asks for it */
static void test_sup_solder_cal_mode(void)
{
    sup_setup();
    settings_t s = *settings_get(); s.tip_index = TIP_INDEX_WELLER; s.setpoint_c = 280; settings_update(&s, env.now_ms);
    cal_t c; cal_default(&c);
    boot_to_off();
    cmd_push(CMD_CAL_SOLDER_MODE, 1); sup_run(100);                       /* no zero calibration yet: refused */
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 200);
    cal_set_zero(&c, 0); cal_store(&c);                                   /* zero done, tip not calibrated */
    CHECK(!settings_tip_ready());
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 200);
    cmd_push(CMD_CAL_SOLDER_MODE, 1); sup_run(100);
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 280);                   /* raised cap */
    s = *settings_get(); s.setpoint_c = 340; settings_update(&s, env.now_ms); sup_run(40);
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 300);                   /* ... but never above 300 */
    cmd_push(CMD_CAL_SOLDER_MODE, 0); sup_run(100);
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 200);                   /* screen left: back to the normal cap */
    cmd_push(CMD_CAL_SOLDER_MODE, 1); sup_run(100);
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 300);
    sup_run(11u * 60u * 1000u);                                           /* the UI died: the mode expires by itself */
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 200);
    cmd_push(CMD_CAL_SOLDER_MODE, 1); sup_run(100);                       /* a calibrated tip is not affected either way */
    make_tip_ready(); sup_run(100);
    CHECK_EQ(sup_active_setpoint(SUP_REG, false), 340 > 450 ? 450 : 340);
}

/* USB update mode: only with the heater off; it ends heating-related activity and is terminal */
static void test_sup_update_mode(void)
{
    sup_setup(); make_tip_ready(); boot_to_off(); to_heat();
    cmd_push(CMD_ENTER_UPDATE, 0); sup_run(40);
    CHECK_EQ(sup_take_refusal(), REFUSE_NOT_OFF);          /* refused while heating */
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(40);
    cmd_push(CMD_ENTER_UPDATE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_UPDATE);
    CHECK(sup_view()->update_since_ms != 0);
    CHECK(!sim_q3()); CHECK(!heater_is_on()); CHECK_EQ(control_mode(), CTRL_OFF);
    fault_raise(FAULT_E02_SENSOR); sup_run(100);           /* nothing pulls it out of UPDATE, and nothing heats */
    CHECK_EQ(sup_view()->state, SUP_UPDATE);
    cmd_push(CMD_HEATER_TOGGLE, 0); sup_run(100);
    CHECK_EQ(sup_view()->state, SUP_UPDATE); CHECK(!sim_q3());
    /* also allowed from PD_WAIT (a PC port without PD) and from FAULT */
    sup_setup(); sup_run(1200);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);
    cmd_push(CMD_ENTER_UPDATE, 0); sup_run(40);
    CHECK_EQ(sup_view()->state, SUP_UPDATE);
    CHECK_EQ(sup_update_refusal(SUP_FAULT), REFUSE_NONE); CHECK_EQ(sup_update_refusal(SUP_REG), REFUSE_NOT_OFF);
}

int main(void)
{
    RUN(test_measurement); RUN(test_closed_loop); RUN(test_control_modes); RUN(test_control_q3_and_supply);
    RUN(test_safety_overtemp); RUN(test_safety_overtemp_idle); RUN(test_safety_sensor); RUN(test_safety_noheat_vdda); RUN(test_safety_slow);
    RUN(test_power_good_path); RUN(test_power_user_change); RUN(test_power_no_pd); RUN(test_power_collapse); RUN(test_power_contract_lost);
    RUN(test_sup_boot_and_gate); RUN(test_sup_verify); RUN(test_sup_ready_band_standby);
    RUN(test_sup_setpoint_boost); RUN(test_sup_faults_and_power); RUN(test_sup_calibration);
    RUN(test_sup_cap_and_auto_heat); RUN(test_sup_solder_cal_mode); RUN(test_sup_update_mode);
    TEST_DONE();
}
