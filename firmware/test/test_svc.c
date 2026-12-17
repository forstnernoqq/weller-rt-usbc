#include "test.h"
#include "../src/svc/tip.h"
#include "../src/svc/calib.h"
#include "../src/svc/fault.h"
#include "../src/svc/settings.h"
#include "../src/lib/crc16.h"
#include "../src/sim/sim_core.h"

/* ---- tip profiles ------------------------------------------------------------------- */
static void test_tip_linear(void)
{
    tip_profile_t t; tip_default_weller_rt(&t);
    CHECK_EQ(tip_emf_from_temp(&t, 30000), 3 * TIP_PLACEHOLDER_NV_PER_K * 100);   /* 300 C * placeholder sensitivity */
    CHECK_EQ(tip_temp_from_emf(&t, 3 * TIP_PLACEHOLDER_NV_PER_K * 100), 30000);
    CHECK_EQ(tip_temp_from_emf(&t, 0), 0);
}

static void test_tip_points(void)
{
    tip_profile_t t; tip_default_weller_rt(&t);
    CHECK(tip_add_point(&t, 15000, 2000000));                 /* 150 C -> 2.0 mV */
    CHECK(tip_is_measured(&t));
    CHECK(tip_add_point(&t, 35000, 5000000));                 /* 350 C -> 5.0 mV */
    CHECK(tip_add_point(&t, 25000, 3600000));                 /* 250 C, inserted in the middle */
    CHECK_EQ(t.n, 3);
    CHECK(t.t_cdeg[0] < t.t_cdeg[1] && t.t_cdeg[1] < t.t_cdeg[2]);
    /* exact points */
    CHECK_EQ(tip_emf_from_temp(&t, 25000), 3600000);
    CHECK_EQ(tip_temp_from_emf(&t, 5000000), 35000);
    /* interpolation between 150 and 250 C */
    CHECK_NEAR(tip_emf_from_temp(&t, 20000), 2800000, 2);
    CHECK_NEAR(tip_temp_from_emf(&t, 2800000), 20000, 2);
    /* below the first point: line through the origin */
    CHECK_NEAR(tip_emf_from_temp(&t, 7500), 1000000, 2);
    /* extrapolation above the last point uses the last slope */
    CHECK(tip_emf_from_temp(&t, 40000) > 5000000);
    /* monotonicity violations and duplicates are refused / replaced */
    CHECK(!tip_add_point(&t, 30000, 3000000));                /* EMF lower than the 250 C point */
    CHECK(tip_add_point(&t, 15500, 2050000));                 /* within 20 K of 150 C: replaces */
    CHECK_EQ(t.n, 3);
    CHECK(tip_add_point(&t, 45000, 6500000));                 /* fourth point */
    CHECK(!tip_add_point(&t, 55000, 8000000));                /* table full */
    /* round trip over the whole range */
    for (int32_t T = 1000; T <= 45000; T += 500) {
        int32_t back = tip_temp_from_emf(&t, tip_emf_from_temp(&t, T));
        CHECK_NEAR(back, T, 3);
    }
}

/* ---- calibration ----------------------------------------------------------------------- */
static void test_cal(void)
{
    cal_t c; cal_default(&c);
    CHECK_EQ(cal_apply(&c, 123456), 123456);
    cal_set_zero(&c, 5000);                                   /* 5 uV offset */
    CHECK(c.flags & CAL_F_ZERO);
    CHECK_EQ(cal_apply(&c, 5000), 0);
    CHECK_EQ(cal_apply(&c, 105000), 100000);

    tip_profile_t t; tip_default_weller_rt(&t);
    /* the real sensitivity is 1 % lower than the profile: measured 4.752 mV + 5 uV offset at 300 C,
       cold junction 25 C -> profile wants (300-25) * placeholder uV/K = 2.75 mV */
    const int32_t want = 275 * (int32_t)TIP_PLACEHOLDER_NV_PER_K;
    int32_t raw = want * 99 / 100 + 5000;
    CHECK(cal_set_gain(&c, &t, 30000, raw, 2500));
    CHECK_NEAR(c.gain_ppm, 10101, 5);                         /* +1.0101 % */
    CHECK_NEAR(cal_apply(&c, raw), want, 50);
    CHECK(!cal_set_gain(&c, &t, 30000, 5000 + 50000 * 10 / 16, 2500));  /* signal far too small */
    CHECK(!cal_set_gain(&c, &t, 30000, 5000 + want * 2, 2500));      /* result beyond +-5 % */
    int32_t total = cal_total_emf(&c, &t, raw, 2500);
    CHECK_NEAR(tip_temp_from_emf(&t, total), 30000, 10);
}

static void test_cal_point_total(void)
{
    cal_t c; cal_default(&c);
    tip_profile_t t; tip_default_weller_rt(&t);
    /* a real sensor of 12 uV/K, cold junction 25 C, first point at 258 C */
    int32_t total;
    CHECK(cal_point_total_emf(&c, &t, 25800, 12000 * 233, 2500, &total));
    CHECK_NEAR(total, 12000 * 258, 40);                      /* total EMF referred to 0 C */
    CHECK(tip_add_point(&t, 25800, total));
    CHECK_NEAR(tip_emf_from_temp(&t, 2500), 12000 * 25, 40); /* the profile now reproduces the cold-junction EMF */
    /* a second, higher point uses the existing first segment for the cold junction */
    CHECK(cal_point_total_emf(&c, &t, 35000, 12000 * 325, 2500, &total));
    CHECK_NEAR(total, 12000 * 350, 80);
    CHECK(tip_add_point(&t, 35000, total));
    CHECK_NEAR(tip_temp_from_emf(&t, 12000 * 300), 30000, 5);
    /* refused: reference barely above the cold junction, or no signal */
    tip_default_weller_rt(&t);
    CHECK(!cal_point_total_emf(&c, &t, 2900, 4000, 2500, &total));
    CHECK(!cal_point_total_emf(&c, &t, 25000, 0, 2500, &total));
}

/* ---- faults ----------------------------------------------------------------------------- */
static void test_fault(void)
{
    fault_init();
    CHECK(!fault_any_blocking());
    fault_raise(FAULT_E02_SENSOR);                            /* auto-clear class */
    CHECK(fault_any_blocking());
    fault_clear(FAULT_E02_SENSOR);
    CHECK(!fault_any_blocking());
    fault_raise(FAULT_E01_OVERTEMP);                          /* latches */
    fault_clear(FAULT_E01_OVERTEMP);
    CHECK(fault_any_blocking());
    CHECK(fault_ack(FAULT_E01_OVERTEMP));
    CHECK(!fault_any_blocking());
    fault_raise(FAULT_E03_NOHEAT);
    CHECK(!fault_ack(FAULT_E03_NOHEAT));                      /* cause still present */
    CHECK_EQ(fault_first(fault_blocking()), FAULT_E03_NOHEAT);
    fault_raise(FAULT_W01_EEPROM);                            /* warnings do not block */
    fault_clear(FAULT_E03_NOHEAT); fault_ack(FAULT_E03_NOHEAT);
    CHECK(!fault_any_blocking());
    CHECK_STR(fault_code(FAULT_E05_POWER), "E05");
    CHECK(fault_count(FAULT_E01_OVERTEMP) == 1);
}

/* ---- settings with a fake EEPROM -------------------------------------------------------------- */
static uint8_t g_ee[256];
static int g_pages_left;          /* power-loss injection: pages that still complete */
static int g_busy_polls;
static bool g_ok;
static int g_pages_written;

static bool fk_read(uint16_t off, uint8_t *dst, uint16_t len) { memcpy(dst, g_ee + off, len); return true; }
static bool fk_page_write(uint16_t off, const uint8_t *src, uint8_t len)
{
    if (g_pages_left == 0) { g_ok = true; g_busy_polls = 1; return true; }   /* power is gone: write silently lost */
    if (g_pages_left > 0) g_pages_left--;
    memcpy(g_ee + off, src, len);
    g_pages_written++;
    g_ok = true;
    g_busy_polls = 2;
    return true;
}
static bool fk_busy(void) { if (g_busy_polls > 0) { g_busy_polls--; return true; } return false; }
static bool fk_last_ok(void) { return g_ok; }
static const store_ops_t FK = { fk_read, fk_page_write, fk_busy, fk_last_ok };

static uint32_t g_t;
static void flush_all(void)
{
    for (int i = 0; i < 4000 && settings_save_pending(); i++) { g_t += 20; settings_task(g_t); }
}

static void boot(load_result_t *r)
{
    settings_init(&FK);
    *r = settings_load();
}

static void test_settings_blank_and_roundtrip(void)
{
    memset(g_ee, 0xFF, sizeof g_ee); g_pages_left = -1; g_t = 100000;
    load_result_t r; boot(&r);
    CHECK(r.eeprom_ok); CHECK(r.blank); CHECK(r.settings_defaulted); CHECK(!r.corrupted);
    CHECK_EQ(settings_get()->setpoint_c, 300);
    CHECK_EQ(settings_get()->pd_target_v, 9);
    CHECK_EQ(settings_get()->tip_index, TIP_INDEX_NONE);
    CHECK(!settings_tip_ready());

    settings_t s = *settings_get();
    s.setpoint_c = 345; s.standby_min = 10; s.flags |= SET_FLAG_UNIT_F; s.heater_r_mohm = 3600;
    settings_update(&s, g_t);
    flush_all();
    CHECK(!settings_save_pending());

    boot(&r);
    CHECK(!r.blank); CHECK(!r.settings_defaulted); CHECK(!r.corrupted);
    CHECK_EQ(settings_get()->setpoint_c, 345);
    CHECK_EQ(settings_get()->standby_min, 10);
    CHECK_EQ(settings_get()->heater_r_mohm, 3600);
    CHECK(settings_get()->flags & SET_FLAG_UNIT_F);
}

static void test_settings_validate(void)
{
    settings_t s; settings_defaults(&s);
    CHECK_EQ(s.flags, SET_FLAG_FLIP | SET_FLAG_SWAP_UD | SET_FLAG_AUTO_DIM);   /* v2 panel: display and +/- turned by default */
    s.setpoint_c = 900; s.standby_temp_c = 5; s.pd_target_v = 20; s.standby_min = 7; s.contrast = 9;
    s.boost_delta_c = 5; s.tip_index = 7;
    settings_validate(&s);
    CHECK_EQ(s.setpoint_c, 450); CHECK_EQ(s.standby_temp_c, 100); CHECK_EQ(s.pd_target_v, 9);
    CHECK_EQ(s.standby_min, 5); CHECK_EQ(s.contrast, 1); CHECK_EQ(s.boost_delta_c, 20);
    CHECK_EQ(s.tip_index, TIP_INDEX_NONE);
    s.pd_target_v = 15; settings_validate(&s);
    CHECK(s.pd_target_v <= 12);                               /* 15 V needs PD_MAX_MV and a confirmed K */
    uint8_t buf[SETTINGS_PAYLOAD]; settings_t u;
    settings_defaults(&s); s.setpoint_c = 275; s.max_temp_c = 380; s.flags = SET_FLAG_FLIP | SET_FLAG_AUTO_HEAT;
    settings_pack(&s, buf); settings_unpack(&u, buf);
    CHECK_EQ(u.setpoint_c, 275); CHECK_EQ(u.max_temp_c, 380); CHECK_EQ(u.flags, SET_FLAG_FLIP | SET_FLAG_AUTO_HEAT);
}

static void test_settings_cal_tip(void)
{
    memset(g_ee, 0xFF, sizeof g_ee); g_pages_left = -1; g_t = 500000;
    load_result_t r; boot(&r);
    cal_t c; cal_default(&c); cal_set_zero(&c, 7000); c.cj_offset_cdeg = -150; c.gain_ppm = 12345; c.flags |= CAL_F_GAIN;
    cal_store(&c);
    tip_profile_t t; tip_default_weller_rt(&t);
    tip_add_point(&t, 20000, 3100000); tip_add_point(&t, 35000, 5600000);
    tip_store_measured(&t);
    flush_all();
    boot(&r);
    CHECK(!r.cal_defaulted); CHECK(!r.tip_defaulted); CHECK(!r.corrupted);
    CHECK_EQ(cal_get()->zero_nv, 7000); CHECK_EQ(cal_get()->gain_ppm, 12345); CHECK_EQ(cal_get()->cj_offset_cdeg, -150);
    CHECK_EQ(settings_get()->tip_index, TIP_INDEX_MEASURED);
    const tip_profile_t *tp = tip_get();
    CHECK(tip_is_measured(tp)); CHECK_EQ(tp->n, 2);
    CHECK_EQ(tip_emf_from_temp(tp, 35000), 5600000);
    CHECK(settings_tip_ready());
    settings_t s = *settings_get(); settings_factory_reset(g_t); flush_all();
    boot(&r);
    CHECK(!settings_tip_ready()); CHECK_EQ(settings_get()->tip_index, TIP_INDEX_NONE);
    (void)s;
}

/* power loss at every page of two consecutive saves: a valid settings image must always survive */
static void test_settings_power_loss(void)
{
    g_t = 900000;
    for (int cut = 0; cut <= 24; cut++) {
        memset(g_ee, 0xFF, sizeof g_ee); g_pages_left = -1; g_t += 200000;
        load_result_t r; boot(&r);
        settings_t s = *settings_get(); s.setpoint_c = 310; settings_update(&s, g_t); flush_all();   /* save 1: 310 */
        g_t += 20000;
        s.setpoint_c = 330; settings_update(&s, g_t);
        g_pages_left = cut;                                      /* power fails during save 2 */
        flush_all();
        g_pages_left = -1;
        boot(&r);
        CHECK(!r.settings_defaulted);                            /* never lose both slots */
        int sp = settings_get()->setpoint_c;
        CHECK(sp == 310 || sp == 330);
        if (cut >= 8) CHECK_EQ(sp, 330);                         /* a whole slot (8 pages) made it */
        /* and a following save still works from that state */
        s = *settings_get(); s.setpoint_c = 355; settings_update(&s, g_t + 40000); g_t += 40000; flush_all();
        boot(&r);
        CHECK_EQ(settings_get()->setpoint_c, 355);
    }
}

static void test_settings_corruption(void)
{
    memset(g_ee, 0xFF, sizeof g_ee); g_pages_left = -1; g_t = 1500000;
    load_result_t r; boot(&r);
    settings_t s = *settings_get(); s.setpoint_c = 320; settings_update(&s, g_t); flush_all();
    g_ee[EE_OFF_SLOT_A + 10] ^= 0x5A;                           /* damage slot A */
    g_ee[EE_OFF_SLOT_B + 10] ^= 0x5A;                           /* and B */
    boot(&r);
    CHECK(r.settings_defaulted); CHECK(r.corrupted);            /* W01 */
    CHECK_EQ(settings_get()->setpoint_c, 300);
}

static void test_settings_variant(void)
{
    memset(g_ee, 0xFF, sizeof g_ee); g_pages_left = -1; g_t = 2000000;
    load_result_t r; boot(&r);
    uint8_t i, a;
    CHECK(!settings_get_display_variant(&i, &a));
    settings_set_display_variant(1, 0x3D);
    settings_t s = *settings_get(); settings_update(&s, g_t); flush_all();
    boot(&r);
    CHECK(settings_get_display_variant(&i, &a)); CHECK_EQ(i, 1); CHECK_EQ(a, 0x3D);
}

int main(void)
{
    RUN(test_tip_linear); RUN(test_tip_points); RUN(test_cal); RUN(test_cal_point_total); RUN(test_fault);
    RUN(test_settings_blank_and_roundtrip); RUN(test_settings_validate); RUN(test_settings_cal_tip);
    RUN(test_settings_power_loss); RUN(test_settings_corruption); RUN(test_settings_variant);
    TEST_DONE();
}
