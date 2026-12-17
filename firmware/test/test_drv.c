#include "test.h"
#include "../src/drv/heater.h"
#include "../src/drv/tc_sensor.h"
#include "../src/drv/buttons.h"
#include "../src/drv/pd_sink.h"
#include "../src/drv/ssd1306.h"
#include "../src/svc/settings.h"
#include "../src/bsp/gpio.h"
#include "../src/bsp/i2c_bus.h"
#include "../src/bsp/clock.h"
#include "../src/sim/sim_core.h"
#include "../src/sim/sim_hw.h"

/* ---- heater (build with HEATER_ENABLED=0: the output must never be enabled) -------------------- */
static void test_heater_timing(void)
{
    heater_timing_t t;
    heater_timing_compute(&t, 50000, 2000, 600, 500, 2000);
    CHECK_EQ(t.t_meas_us, 48900);
    CHECK_EQ(t.t_hole_us, 46900);
    CHECK_EQ(t.ccr_max_us, 44900);                         /* the two soft ramps cost one ramp length */
    CHECK_EQ(t.duty_max_pm, 898);
    CHECK_EQ(heater_duty_to_carrier_pm(&t, 0), 0);
    CHECK_EQ(heater_duty_to_carrier_pm(&t, 449), 500);     /* half the carrier over the 44.9 ms effective window */
    CHECK_EQ(heater_duty_to_carrier_pm(&t, 898), 1000);
    CHECK_EQ(heater_duty_to_carrier_pm(&t, 1000), 1000);   /* the hole stays: "always on" is impossible */
    CHECK_EQ(heater_duty_to_carrier_pm(&t, 65535), 1000);
    CHECK_EQ(heater_carrier_to_duty_pm(&t, 1000), 898);
    CHECK_EQ(heater_carrier_to_duty_pm(&t, 500), 449);
    CHECK(t.t_hole_us + t.blank_us + t.burst_us + t.guard_us <= t.frame_us);
    heater_timing_compute(&t, 50000, 2000, 600, 500, 0);   /* hard edges: the old numbers */
    CHECK_EQ(t.ccr_max_us, 46900); CHECK_EQ(t.duty_max_pm, 938);
    heater_timing_compute(&t, 50000, 2000, 600, 500, 60000);   /* a ramp longer than the window allows no power at all */
    CHECK_EQ(t.ccr_max_us, 0); CHECK_EQ(heater_duty_to_carrier_pm(&t, 500), 0);
}

static void test_heater_truth_table(void)
{
    for (unsigned m = 0; m < 256; m++) {
        CHECK(heater_allowed_for((uint8_t)m, true) == ((m & IL_ALL) == IL_ALL));
        CHECK(!heater_allowed_for((uint8_t)m, false));
    }
}

static void test_heater_build_disabled(void)
{
    sim_gpio_reset();
    heater_init();
    heater_set_interlocks(IL_ALL);
    heater_q3(true);
    CHECK(!heater_allowed());                               /* HEATER_ENABLED == 0 */
    heater_set_duty_pm(500);
    CHECK(!sim_heater_pin_timer());
    CHECK(!heater_is_on());
}

/* ---- thermocouple sensor ------------------------------------------------------------------------ */
static void test_tc_sensor(void)
{
    CHECK_NEAR(tc_sensor_vdd_mv(1489), 3300, 2);                /* VREFINT 1.2 V nominal */
    CHECK_NEAR(tc_sensor_vdd_mv(1638), 3000, 2);
    CHECK_EQ(tc_sensor_vdd_mv(0), 0);
    CHECK_NEAR(tc_sensor_pin_uv(32760, 3310), 1655000, 2);
    CHECK_NEAR(tc_sensor_emf_nv(32760, 3310), 4214800, 300);    /* 1.655 V / 392.67 (R16 47k, R17 120R) */
    CHECK_EQ(tc_sensor_emf_nv(0, 3310), 0);
    CHECK_NEAR(tc_sensor_emf_nv(65520, 3310), 8429400, 500);    /* full scale ~ 8.4 mV */
    CHECK(tc_sensor_flags(65000) & TCF_OVERRANGE);
    CHECK(tc_sensor_flags(10) & TCF_UNDERRANGE);
    CHECK_EQ(tc_sensor_flags(30000), 0);
    /* 120k/15k dividers: 12 V -> 1.333 V -> 1650 counts */
    CHECK_NEAR(tc_sensor_sense_mv(1650, 3310), 12000, 15);
    CHECK_NEAR(tc_sensor_sense_mv(1237, 3310), 9000, 15);
    CHECK_EQ(tc_sensor_sense_mv(0, 3310), 0);
    /* NTC 10k B3435 against 10k: ratiometric */
    CHECK_EQ(tc_sensor_ntc_cdeg(2048), 2500);
    CHECK_EQ(tc_sensor_ntc_cdeg(1854), 3000);
    CHECK_NEAR(tc_sensor_ntc_cdeg(1951), 2750, 10);
    CHECK_NEAR(tc_sensor_ntc_cdeg(3729), -2500, 1);
    CHECK_NEAR(tc_sensor_ntc_cdeg(412), 9500, 1);
    CHECK_EQ(tc_sensor_ntc_cdeg(4095), NTC_INVALID);           /* open NTC */
    CHECK_EQ(tc_sensor_ntc_cdeg(20), NTC_INVALID);             /* shorted NTC */
    int32_t prev = INT32_MIN;
    for (int a = 3813; a >= 194; a--) { int32_t t = tc_sensor_ntc_cdeg((uint16_t)a); CHECK(t != NTC_INVALID && t >= prev); prev = t; }
}

/* ---- buttons -------------------------------------------------------------------------------------- */
static int count_type(btn_event_t *ev, int n, int btn, int type)
{
    int c = 0;
    for (int i = 0; i < n; i++) if (ev[i].btn == btn && ev[i].type == type) c++;
    return c;
}

static int run_buttons(uint32_t t0, uint32_t ms, uint8_t raw, btn_event_t *ev, int n0)
{
    int n = n0;
    for (uint32_t t = 0; t < ms; t += 5) {
        buttons_sample(raw, t0 + t);
        btn_event_t e;
        while (buttons_pop(&e)) ev[n++] = e;
    }
    return n;
}

static void test_buttons_short_long(void)
{
    btn_event_t ev[64]; int n = 0;
    buttons_init();
    n = run_buttons(0, 100, 0, ev, n);
    n = run_buttons(100, 200, BTN_OK_BIT, ev, n);            /* 200 ms press */
    n = run_buttons(300, 200, 0, ev, n);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_PRESS), 1);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_SHORT), 1);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_RELEASE), 1);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_LONG), 0);

    n = 0;
    n = run_buttons(1000, 1200, BTN_OK_BIT, ev, n);          /* 1.2 s */
    n = run_buttons(2200, 100, 0, ev, n);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_LONG), 1);
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_SHORT), 0);   /* no SHORT after a LONG */
    CHECK_EQ(count_type(ev, n, BTN_OK, BTN_EVT_REPEAT), 0);  /* OK does not repeat */

    n = 0;                                                   /* a 10 ms glitch is not a press */
    n = run_buttons(5000, 10, BTN_OK_BIT, ev, n);
    n = run_buttons(5010, 200, 0, ev, n);
    CHECK_EQ(n, 0);
}

static void test_buttons_repeat(void)
{
    btn_event_t ev[200]; int n = 0;
    buttons_init();
    n = run_buttons(0, 3600, BTN_UP_BIT, ev, n);
    n = run_buttons(3600, 100, 0, ev, n);
    CHECK_EQ(count_type(ev, n, BTN_UP, BTN_EVT_PRESS), 1);
    CHECK_EQ(count_type(ev, n, BTN_UP, BTN_EVT_SHORT), 0);   /* repeating: no SHORT */
    int reps = count_type(ev, n, BTN_UP, BTN_EVT_REPEAT);
    CHECK(reps >= 28 && reps <= 33);                         /* 100 ms period from 0.5 s to 3.6 s */
    int m1 = 0, m2 = 0, m4 = 0;
    for (int i = 0; i < n; i++) if (ev[i].type == BTN_EVT_REPEAT) { if (ev[i].mult == 1) m1++; if (ev[i].mult == 2) m2++; if (ev[i].mult == 4) m4++; }
    CHECK(m1 > 5 && m2 > 5 && m4 > 3);                       /* x1, then x2 after 1.5 s, then x4 after 3 s */
    CHECK_EQ(count_type(ev, n, BTN_UP, BTN_EVT_LONG), 1);
}

static void test_buttons_combo(void)
{
    btn_event_t ev[200]; int n = 0;
    buttons_init();
    n = run_buttons(0, 1500, BTN_UP_BIT | BTN_DOWN_BIT, ev, n);
    CHECK_EQ(count_type(ev, n, BTN_UP, BTN_EVT_COMBO_UD_LONG), 1);
}

/* ---- USB PD sink ------------------------------------------------------------------------------------- */
static void test_pd_helpers(void)
{
    /* Source_Capabilities with 5 V 3 A, 9 V 3 A, 12 V 3 A, 15 V 3 A, 20 V 2.25 A and a PPS APDO */
    uint8_t m[2 + 4 * 6];
    const uint32_t pdo[6] = { (100u << 10) | 300u, (180u << 10) | 300u, (240u << 10) | 300u, (300u << 10) | 300u,
                              (400u << 10) | 225u, (3u << 30) | 0x123456u };
    const uint16_t h = (uint16_t)(0x01u | (2u << 6) | (1u << 8) | (6u << 12));
    m[0] = (uint8_t)h; m[1] = (uint8_t)(h >> 8);
    for (int i = 0; i < 6; i++) for (int k = 0; k < 4; k++) m[2 + 4 * i + k] = (uint8_t)(pdo[i] >> (8 * k));
    pd_pdo_t p[PD_MAX_PDO];
    CHECK_EQ(pd_parse_caps(m, sizeof m, p), 6);
    CHECK_EQ(p[0].mv, 5000); CHECK_EQ(p[0].ma, 3000);
    CHECK_EQ(p[2].mv, 12000); CHECK_EQ(p[4].mv, 20000); CHECK_EQ(p[4].ma, 2250);
    CHECK_EQ(p[5].mv, 0);                                       /* the APDO is not a fixed supply */
    CHECK_EQ(pd_select_pdo(p, 6, 9000), 2);
    CHECK_EQ(pd_select_pdo(p, 6, 12000), 3);
    CHECK_EQ(pd_select_pdo(p, 6, 15000), 3);                    /* PD_MAX_MV = 12 V: 15 V and 20 V are never chosen */
    CHECK_EQ(pd_select_pdo(p, 6, 20000), 3);
    CHECK_EQ(pd_select_pdo(p, 6, 8000), 1);
    CHECK_EQ(pd_select_pdo(p, 1, 12000), 1);
    const uint32_t rdo = pd_build_rdo(3, 3000);
    CHECK_EQ(rdo >> 28, 3); CHECK_EQ((rdo >> 10) & 0x3FFu, 300); CHECK_EQ(rdo & 0x3FFu, 300); CHECK(rdo & (1u << 24));
    const uint16_t hh = pd_header(PD_DATA_REQUEST, 1, 5, 2);
    CHECK_EQ(hh & 0x1F, 2); CHECK_EQ((hh >> 6) & 3, 2); CHECK_EQ((hh >> 9) & 7, 5); CHECK_EQ((hh >> 12) & 7, 1);
    CHECK_EQ(hh & 0x0120, 0);                                   /* sink, UFP */
    /* a truncated message never reads past its end */
    CHECK_EQ(pd_parse_caps(m, 2 + 4 * 2, p), 2);
}

static void pd_run(uint32_t ms) { for (uint32_t i = 0; i < ms; i++) { sim_time_advance_ms(1); sim_pd_step_ms(millis()); pd_sink_step(millis()); } }

static void test_pd_sink_negotiation(void)
{
    static const uint16_t MV[] = { 5000, 9000, 12000, 15000, 20000 }, MA[] = { 3000, 3000, 3000, 3000, 2250 };
    sim_time_set_us(20000000);
    sim_pd_reset();
    pd_sink_init();
    pd_sink_set_max_mv(12000);
    pd_run(100);
    CHECK_EQ(pd_sink_status()->state, PDS_DETACHED);
    sim_pd_plug(MV, MA, 5);
    pd_run(60);
    CHECK_EQ(pd_sink_status()->state, PDS_WAIT_CAPS);            /* attached after the debounce, capabilities follow */
    CHECK_EQ(pd_sink_status()->cc, 1);
    pd_run(300);
    CHECK_EQ(pd_sink_status()->state, PDS_READY);
    CHECK(pd_sink_status()->contract);
    CHECK_EQ(pd_sink_status()->contract_mv, 12000);
    CHECK_EQ(pd_sink_status()->contract_ma, 3000);
    CHECK_EQ(sim_pd.vbus_mv, 12000);
    CHECK_EQ(sim_pd.requests, 1); CHECK_EQ(sim_pd.bad_requests, 0);
    CHECK_EQ(pd_sink_status()->n_pdo, 5);
    const uint32_t seq = pd_sink_status()->contract_seq;

    /* the user lowers the target: a new request, the contract follows */
    pd_sink_set_max_mv(9000);
    pd_run(5);
    CHECK(!pd_sink_status()->contract);                         /* the voltage is moving */
    pd_run(200);
    CHECK_EQ(pd_sink_status()->contract_mv, 9000); CHECK_EQ(sim_pd.vbus_mv, 9000);
    CHECK(pd_sink_status()->contract_seq != seq);

    /* never above the build ceiling, whatever is asked */
    pd_sink_set_max_mv(20000);
    pd_run(200);
    CHECK_EQ(pd_sink_status()->contract_mv, 12000); CHECK(sim_pd.vbus_mv <= PD_MAX_MV);

    /* the source re-sends its capabilities: the sink requests again and stays at 12 V */
    sim_pd_send_caps();
    pd_run(200);
    CHECK_EQ(pd_sink_status()->state, PDS_READY); CHECK_EQ(pd_sink_status()->contract_mv, 12000);

    /* soft reset from the source: Accept, new capabilities, new contract */
    sim_pd_send_soft_reset();
    pd_run(400);
    CHECK_EQ(pd_sink_status()->state, PDS_READY); CHECK_EQ(pd_sink_status()->contract_mv, 12000);
    CHECK(pd_sink_status()->soft_resets >= 1);

    /* a source that rejects: the old contract stays */
    sim_pd.reject_all = true;
    pd_sink_set_max_mv(9000);
    pd_run(200);
    CHECK_EQ(pd_sink_status()->state, PDS_READY); CHECK_EQ(pd_sink_status()->contract_mv, 12000);
    CHECK(pd_sink_status()->rejects >= 1);
    const uint32_t req = sim_pd.requests;
    pd_run(1000);
    CHECK_EQ(sim_pd.requests, req);                             /* no request storm after a Reject */
}

static void test_pd_sink_without_pd(void)
{
    sim_time_set_us(30000000);
    sim_pd_reset();
    pd_sink_init();
    pd_sink_set_max_mv(12000);
    sim_pd_plug_plain5v();
    pd_run(1000);
    CHECK_EQ(pd_sink_status()->state, PDS_WAIT_CAPS);
    pd_run(2500);
    CHECK_EQ(pd_sink_status()->state, PDS_NO_PD);               /* 5 V only */
    CHECK(!pd_sink_status()->contract);

    /* a source with only 5 V: contract at 5 V */
    static const uint16_t MV[] = { 5000 }, MA[] = { 2000 };
    sim_pd_reset(); pd_sink_init(); pd_sink_set_max_mv(12000);
    sim_pd_plug(MV, MA, 1);
    pd_run(500);
    CHECK_EQ(pd_sink_status()->state, PDS_READY); CHECK_EQ(pd_sink_status()->contract_mv, 5000);
    CHECK_EQ(pd_sink_status()->contract_ma, 2000);
}

/* ---- SSD1306 -------------------------------------------------------------------------------------------- */
static void run_oled(int ms)
{
    for (int i = 0; i < ms; i++) {
        sim_time_advance_ms(1);
        ssd1306_task(millis());
        sim_i2c_pump_all();
        ssd1306_task(millis());
    }
}

static void oled_fresh(uint8_t variant)
{
    sim_time_set_us(10000000);
    sim_i2c_reset(); i2c_init(400000);
    sim_frame_set_phase_us(5000);                            /* early in the frame: quiet window allows */
    ssd1306_start(variant, 1, millis());
}

static void test_oled_init_stream(void)
{
    uint8_t b[40];
    uint16_t n = ssd1306_build_init(&display_variants[0], 0xAF, b, sizeof b);
    const uint8_t golden[] = { 0xAE, 0xD5, 0x80, 0xA8, 0x0F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8,
                               0xDA, 0x02, 0x81, 0xAF, 0xD9, 0x22, 0xDB, 0x40, 0xA4, 0xA6, 0x21, 0x00, 0x5F, 0x22, 0x00, 0x01 };
    CHECK_EQ(n, sizeof golden);
    CHECK(memcmp(b, golden, sizeof golden) == 0);            /* §3.4 listing */
    CHECK_EQ(b[15], 0x02);
    uint8_t w[8];
    CHECK_EQ(ssd1306_build_window(&display_variants[1], w, sizeof w), 6);
    CHECK_EQ(w[1], 32); CHECK_EQ(w[2], 0x7F);                /* variant B: columns 32..127 */
    uint16_t m = ssd1306_build_soft_refresh(&display_variants[0], 0x8F, b, sizeof b);
    CHECK(m > 10); CHECK_EQ(b[0], 0xA8);
    for (uint16_t i = 0; i < m; i++) { CHECK(b[i] != 0xAE); }                      /* a soft refresh never switches the display off */
    CHECK_EQ(b[m - 1], 0xAF);                                                       /* but switches it on again if it lost its state */
    CHECK_EQ(ssd1306_contrast_for_level(0), 0x3F); CHECK_EQ(ssd1306_contrast_for_level(1), 0x8F); CHECK_EQ(ssd1306_contrast_for_level(2), 0xCF);
}

static void make_pattern(uint8_t *fb)
{
    for (int i = 0; i < 192; i++) fb[i] = (uint8_t)(0x11 * (i % 15) + 3);
}

static void test_oled_bringup_and_frame(void)
{
    oled_fresh(0);
    run_oled(30);
    CHECK(ssd1306_state() != OLED_RUN);                     /* still initialising: 100 ms VCC wait */
    run_oled(300);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    CHECK(sim_oled_display_on()); CHECK(sim_oled_charge_pump());
    CHECK_EQ(ssd1306_addr(), 0x3C);
    uint8_t fb[192], got[192];
    make_pattern(fb);
    ssd1306_submit_frame(fb);
    run_oled(50);
    sim_oled_get_region(got, 0, 96, 2);
    CHECK(memcmp(fb, got, 192) == 0);
    int pushes = (int)ssd1306_stats()->pushes;
    run_oled(300);
    CHECK_EQ((int)ssd1306_stats()->pushes, pushes);               /* unchanged frame is not re-sent... */
    run_oled(1200);
    CHECK((int)ssd1306_stats()->pushes > pushes);                 /* ...but at least once a second */
    run_oled(2500);
    CHECK(ssd1306_stats()->soft_refreshes >= 1);
    CHECK(ssd1306_ready());
}

static void test_oled_variant_offset(void)
{
    oled_fresh(1);
    run_oled(400);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    uint8_t fb[192], got[192];
    make_pattern(fb);
    ssd1306_submit_frame(fb);
    run_oled(50);
    sim_oled_get_region(got, 32, 96, 2);                                /* visible window starts at column 32 */
    CHECK(memcmp(fb, got, 192) == 0);
}

/* panels other than 96x16 (found on hardware: the assembled OLED shows only 64 columns): init stream, split frame jobs, GDDRAM position */
static void geometry_case(uint8_t variant, uint8_t width, uint8_t pages, uint8_t col, uint8_t mux)
{
    uint8_t b[40];
    const uint16_t n = ssd1306_build_init(&display_variants[variant], 0x8F, b, sizeof b);
    int has_mux = 0, has_col = 0, has_pg = 0;
    for (uint16_t i = 0; i + 2 < n; i++) {
        if (b[i] == 0xA8 && b[i + 1] == mux) has_mux = 1;
        if (b[i] == 0x21 && b[i + 1] == col && b[i + 2] == col + width - 1) has_col = 1;
        if (b[i] == 0x22 && b[i + 1] == 0 && b[i + 2] == pages - 1) has_pg = 1;
    }
    CHECK(has_mux && has_col && has_pg);

    oled_fresh(variant);
    run_oled(500);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    CHECK_EQ(ssd1306_width(), width); CHECK_EQ(ssd1306_pages(), pages); CHECK_EQ(ssd1306_fb_bytes(), width * pages);
    uint8_t fb[OLED_FB_MAX], got[OLED_FB_MAX];
    for (int i = 0; i < width * pages; i++) fb[i] = (uint8_t)(0x11 * (i % 15) + 3);
    ssd1306_submit_frame(fb);
    run_oled(80);
    sim_oled_get_region(got, col, width, pages);
    CHECK(memcmp(fb, got, (size_t)width * pages) == 0);                  /* every page landed at its place */
    uint8_t outside[8];                                                    /* nothing leaked into columns outside the window */
    sim_oled_get_region(outside, (uint8_t)(col + width), 1, 1);
    CHECK(outside[0] == 0x00 || outside[0] == 0xA5);                       /* cleared or never touched */
    const int pushes = (int)ssd1306_stats()->pushes;
    run_oled(300);
    CHECK_EQ((int)ssd1306_stats()->pushes, pushes);                        /* unchanged frames are not re-sent */
    fb[width * pages - 1] ^= 0xFF; ssd1306_submit_frame(fb);              /* last page changes: the whole frame is pushed again */
    run_oled(80);
    sim_oled_get_region(got, col, width, pages);
    CHECK(memcmp(fb, got, (size_t)width * pages) == 0);
}

static void test_oled_geometries(void)
{
    geometry_case(3, 64, 4, 32, 0x1F);          /* 0.49" 64x32: 256 bytes -> two jobs */
    geometry_case(4, 72, 5, 28, 0x27);          /* 0.42" 72x40: 360 bytes -> two jobs */
    geometry_case(0, 96, 2, 0, 0x0F);           /* the original panel: one job */

    display_variant_t bad = display_variants[DISPLAY_VARIANT_CUSTOM];
    oled_fresh(0); run_oled(400);
    bad.width = 130;                            /* does not fit into the 128 columns of GDDRAM */
    ssd1306_set_custom(&bad);
    CHECK_EQ(ssd1306_variant(), 0);             /* rejected */
    bad.width = 64; bad.pages = 8;              /* 512 bytes: more than the frame buffer */
    ssd1306_set_custom(&bad);
    CHECK_EQ(ssd1306_variant(), 0);
    bad.pages = 4; bad.col_start = 80;          /* window would end beyond column 127 */
    ssd1306_set_custom(&bad);
    CHECK_EQ(ssd1306_variant(), 0);
    bad.col_start = 32;
    ssd1306_set_custom(&bad);
    CHECK_EQ(ssd1306_variant(), DISPLAY_VARIANT_CUSTOM);
}

/* ---- settings in the MCU flash (EEPROM not fitted) ---------------------------------------------------- */
#include "../src/drv/flash_store.h"
static void fs_run(uint32_t ms, bool allow_erase)
{
    for (uint32_t i = 0; i < ms; i++) { sim_time_advance_ms(1); flash_store_task(millis(), allow_erase); }
}
static void fs_poke(uint8_t off, uint8_t v) { const store_ops_t *o = flash_store_ops(); CHECK(o->page_write(off, &v, 1)); }
static uint8_t fs_peek(uint8_t off) { uint8_t v = 0; CHECK(flash_store_ops()->read(off, &v, 1)); return v; }
static void fs_fresh(void) { sim_flash_reset(); sim_time_set_us(10000000); flash_store_init(); }

static void test_flash_store_persists(void)
{
    fs_fresh();
    CHECK(flash_store_stats()->blank);
    CHECK_EQ(fs_peek(0), 0xFF); CHECK_EQ(fs_peek(255), 0xFF);                   /* looks like a blank EEPROM image: first start */
    fs_poke(16, 0x42);
    CHECK(flash_store_stats()->dirty);
    fs_run(100, true);
    CHECK_EQ(flash_store_stats()->commits, 0);                                  /* changes are collected for 300 ms */
    fs_run(300, true);
    CHECK_EQ(flash_store_stats()->commits, 1); CHECK(!flash_store_stats()->dirty); CHECK_EQ(flash_store_stats()->step, 0);
    CHECK_EQ(sim_flash_erases, 2); CHECK_EQ(sim_flash_programs, 2);             /* one record = two pages */
    flash_store_init();                                                         /* "reboot" */
    CHECK(!flash_store_stats()->blank); CHECK_EQ(flash_store_stats()->seq, 1); CHECK_EQ(fs_peek(16), 0x42); CHECK_EQ(fs_peek(17), 0xFF);
    CHECK_EQ(flash_store_stats()->slot, 0);
    fs_poke(16, 0x42);                                                          /* writing the same value is not a change */
    CHECK(!flash_store_stats()->dirty);
    fs_poke(250, 0x77); fs_run(310, true);                                      /* a byte in page B of the record */
    flash_store_init();
    CHECK_EQ(fs_peek(250), 0x77); CHECK_EQ(fs_peek(16), 0x42); CHECK_EQ(flash_store_stats()->slot, 1);
    CHECK_EQ(sim_flash_violations, 0);
}

static void test_flash_store_rotation_and_stall_rule(void)
{
    fs_fresh();
    fs_poke(1, 1);
    fs_run(3000, false);                                                        /* no CPU stall allowed: nothing is written */
    CHECK_EQ(flash_store_stats()->commits, 0); CHECK_EQ(sim_flash_erases, 0); CHECK_EQ(sim_flash_programs, 0);
    fs_run(5, true);                                                            /* one page operation per call */
    CHECK_EQ(flash_store_stats()->commits, 1); CHECK_EQ(sim_flash_erases + sim_flash_programs, 4);
    for (int i = 0; i < 20; i++) { fs_poke(1, (uint8_t)(10 + i)); fs_run(310, true); }   /* around the 8 slots more than twice */
    CHECK_EQ(flash_store_stats()->commits, 21); CHECK_EQ(flash_store_stats()->seq, 21);
    CHECK_EQ(flash_store_stats()->slot, 20 % FSTORE_SLOTS);
    flash_store_init();
    CHECK_EQ(fs_peek(1), 29); CHECK_EQ(flash_store_stats()->seq, 21);
    CHECK_EQ(sim_flash_erases, 42);                                             /* wear is spread over all 16 pages */
    CHECK_EQ(sim_flash_violations, 0);
    CHECK_EQ(flash_store_stats()->errors, 0);
    /* a change in the middle of a write: the record holds one consistent image, the second change follows */
    fs_poke(2, 0x55); fs_run(301, false); fs_run(3, true);                      /* erase A, erase B, program A */
    fs_poke(250, 0x66);
    fs_run(400, true);
    flash_store_init();
    CHECK_EQ(fs_peek(2), 0x55); CHECK_EQ(fs_peek(250), 0x66);
    CHECK_EQ(flash_store_stats()->errors, 0);
}

static void test_flash_store_power_loss_at_every_step(void)
{
    for (int torn = 0; torn < 2; torn++) {
        for (int cut = 0; cut <= 4; cut++) {
            fs_fresh();
            fs_poke(5, 0xA1); fs_poke(200, 0x5A); fs_run(310, true);           /* record 1 is safe */
            fs_poke(5, 0xB2); fs_poke(250, 0x7E);
            sim_flash_cut_after(cut, torn != 0);                                /* power dies during the (cut+1)-th page operation */
            fs_run(400, true);
            sim_flash_power_back();
            flash_store_init();                                                 /* reboot */
            if (cut < 4) { CHECK_EQ(fs_peek(5), 0xA1); CHECK_EQ(fs_peek(250), 0xFF); CHECK_EQ(flash_store_stats()->seq, 1); }
            else { CHECK_EQ(fs_peek(5), 0xB2); CHECK_EQ(fs_peek(250), 0x7E); CHECK_EQ(flash_store_stats()->seq, 2); }
            CHECK_EQ(fs_peek(200), 0x5A);
            fs_poke(5, 0xC3);                                                   /* and the store keeps working past the junk slot */
            fs_run(2500, true);
            flash_store_init();
            CHECK_EQ(fs_peek(5), 0xC3);
            CHECK(flash_store_stats()->seq >= 2);
            CHECK_EQ(sim_flash_violations, 0);
        }
    }
}

static void test_flash_store_survives_corruption(void)
{
    fs_fresh();
    fs_poke(9, 0x11); fs_run(310, true);
    fs_poke(9, 0x22); fs_run(310, true);
    uint8_t *f = sim_flash_data();
    f[2 * 256 + 16 + 9] ^= 0x04;                                                /* a bit flips in record 2 (slot 1) */
    flash_store_init();
    CHECK_EQ(fs_peek(9), 0x11); CHECK_EQ(flash_store_stats()->seq, 1);          /* falls back to record 1 */
    f[16 + 9] ^= 0x01;                                                          /* ...and record 1 is damaged too */
    flash_store_init();
    CHECK(flash_store_stats()->blank); CHECK_EQ(fs_peek(9), 0xFF);              /* blank: defaults, no crash */
}

/* the real settings engine on top of the flash store */
static void test_flash_store_with_settings_engine(void)
{
    fs_fresh();
    settings_init(flash_store_ops());
    load_result_t r = settings_load();
    CHECK(r.eeprom_ok); CHECK(r.blank);
    settings_t s = *settings_get();
    s.setpoint_c = 280; s.standby_min = 10;
    settings_update(&s, millis());
    for (int i = 0; i < 6000; i++) { sim_time_advance_ms(1); settings_task(millis()); flash_store_task(millis(), true); }
    CHECK(flash_store_stats()->commits >= 1);
    settings_init(flash_store_ops());                                           /* power cycle */
    flash_store_init();
    r = settings_load();
    CHECK(r.eeprom_ok); CHECK(!r.blank); CHECK(!r.corrupted);
    CHECK_EQ(settings_get()->setpoint_c, 280); CHECK_EQ(settings_get()->standby_min, 10);
}

static void test_oled_probe_alt_address(void)
{
    oled_fresh(0);
    sim_oled_set_addr(0x3D);
    run_oled(400);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    CHECK_EQ(ssd1306_addr(), 0x3D);
}

static void test_oled_missing_then_found(void)
{
    oled_fresh(0);
    sim_oled_set_addr(0);                                    /* nothing answers */
    run_oled(300);
    CHECK_EQ(ssd1306_state(), OLED_FAILED);
    CHECK(ssd1306_failed_since_ms() != 0);
    sim_oled_set_addr(0x3C);
    run_oled(5600);                                          /* retry after 5 s */
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    CHECK_EQ(ssd1306_failed_since_ms(), 0);
}

static void test_oled_recovery(void)
{
    oled_fresh(0);
    run_oled(400);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    uint8_t fb[192], got[192];
    make_pattern(fb); ssd1306_submit_frame(fb);
    run_oled(50);
    int rec0 = sim_i2c_recover_calls;
    /* three consecutive failures -> bus recovery + full re-init */
    sim_i2c_fail_next(3, I2C_TIMEOUT);
    fb[0] ^= 0xFF; ssd1306_submit_frame(fb);
    run_oled(1000);
    CHECK(sim_i2c_recover_calls > rec0);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    run_oled(100);
    sim_oled_get_region(got, 0, 96, 2);
    CHECK(memcmp(fb, got, 192) == 0);                        /* the image is back after the re-init */
    CHECK(sim_oled_reset_pulses() >= 1);                     /* ...after a pulse on RES# (v2: PB12) */
    CHECK(ssd1306_stats()->reinits + ssd1306_stats()->recoveries >= 1);
    /* a dead bus leads to DISPLAY_FAILED after 10 failures, and it recovers when the bus does */
    sim_i2c_set_fail_all(true, I2C_NACK);
    fb[1] ^= 0xFF; ssd1306_submit_frame(fb);
    run_oled(3000);
    CHECK_EQ(ssd1306_state(), OLED_FAILED);
    sim_i2c_set_fail_all(false, I2C_NACK);
    run_oled(6500);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
}

static void test_oled_quiet_window(void)
{
    oled_fresh(0);
    run_oled(400);
    uint8_t fb[192];
    make_pattern(fb);
    sim_frame_set_phase_us(48900);                           /* inside the ADC window: no I2C may start */
    ssd1306_submit_frame(fb);
    int p0 = (int)ssd1306_stats()->pushes;
    for (int i = 0; i < 20; i++) { sim_time_advance_ms(1); sim_frame_set_phase_us(48900); ssd1306_task(millis()); sim_i2c_pump_all(); }
    CHECK_EQ((int)ssd1306_stats()->pushes, p0);
    sim_frame_set_phase_us(10000);
    run_oled(20);
    CHECK((int)ssd1306_stats()->pushes > p0);
}

static void test_oled_sleep_wake(void)
{
    oled_fresh(0);
    run_oled(400);
    ssd1306_sleep(true);
    run_oled(20);
    CHECK(!sim_oled_display_on()); CHECK(!sim_oled_charge_pump());
    uint8_t fb[192]; make_pattern(fb); ssd1306_submit_frame(fb);
    int pushes = (int)ssd1306_stats()->pushes;
    run_oled(1500);
    CHECK_EQ((int)ssd1306_stats()->pushes, pushes);               /* nothing is pushed while asleep */
    ssd1306_sleep(false);
    run_oled(60);
    CHECK(sim_oled_charge_pump()); CHECK(!sim_oled_display_on());   /* waits for VCC */
    run_oled(200);
    CHECK(sim_oled_display_on());
    run_oled(200);
    CHECK((int)ssd1306_stats()->pushes > pushes);
}

int main(void)
{
    RUN(test_heater_timing); RUN(test_heater_truth_table); RUN(test_heater_build_disabled);
    RUN(test_tc_sensor);
    RUN(test_buttons_short_long); RUN(test_buttons_repeat); RUN(test_buttons_combo);
    RUN(test_pd_helpers); RUN(test_pd_sink_negotiation); RUN(test_pd_sink_without_pd);
    RUN(test_oled_init_stream); RUN(test_oled_bringup_and_frame); RUN(test_oled_variant_offset); RUN(test_oled_geometries);
    RUN(test_flash_store_persists); RUN(test_flash_store_rotation_and_stall_rule); RUN(test_flash_store_power_loss_at_every_step);
    RUN(test_flash_store_survives_corruption); RUN(test_flash_store_with_settings_engine);
    RUN(test_oled_probe_alt_address); RUN(test_oled_missing_then_found); RUN(test_oled_recovery);
    RUN(test_oled_quiet_window); RUN(test_oled_sleep_wake);
    TEST_DONE();
}
