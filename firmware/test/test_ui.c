#include "test.h"
#include "../src/app/ui/ui.h"
#include "../src/app/cmd.h"
#include "../src/svc/fault.h"
#include "../src/sim/sim_core.h"
#include <stdlib.h>

/* ---- fixtures ------------------------------------------------------------------------------------ */
static sup_view_t V;
static meas_t M;
static power_status_t PD;
static settings_t S;
static cal_t C;
static ui_inputs_t IN;
static ui_t U;

static uint8_t g_ee[256];
static bool fk_read(uint16_t o, uint8_t *d, uint16_t l) { memcpy(d, g_ee + o, l); return true; }
static bool fk_write(uint16_t o, const uint8_t *s, uint8_t l) { memcpy(g_ee + o, s, l); return true; }
static bool fk_busy(void) { return false; }
static bool fk_ok(void) { return true; }
static const store_ops_t FK = { fk_read, fk_write, fk_busy, fk_ok };

static void setup(void)
{
    memset(g_ee, 0xFF, sizeof g_ee);
    settings_init(&FK); (void)settings_load();
    memset(&V, 0, sizeof V); memset(&M, 0, sizeof M); memset(&PD, 0, sizeof PD);
    cal_default(&C);
    S = *settings_get();
    S.flags &= (uint8_t)~SET_FLAG_SWAP_UD;                   /* these tests use the key names; the swap has its own test */
    V.state = SUP_OFF; V.temp_c = 24; V.temp_valid = true; V.setpoint_c = 320; V.user_setpoint_c = 320;
    V.tip_usable = true; V.tip_ready = true; V.pd_v = 9; V.pd_target_v = 9;
    IN = (ui_inputs_t){ .view = &V, .meas = &M, .pd = &PD, .settings = &S, .cal = &C, .display_ok = true,
                        .reset_cause = "POWER", .serial32 = 0xA1B2C3D4u, .boots = 7, .heater_minutes = 123 };
    ui_init(&U);
    U.in = &IN;
    cmd_init();
    fault_init();
}

static int g_panel64;                                        /* 1: render and compare the 64x32 layout */
static void use_panel(int is64)
{
    g_panel64 = is64;
    if (is64) gfx_set_size(64, 32); else gfx_set_size(96, 16);
}

static void read_golden(const char *name, char *out, size_t n)
{
    char path[128];
    snprintf(path, sizeof path, g_panel64 ? "test/golden64/%s.txt" : "test/golden/%s.txt", name);
    FILE *f = fopen(path, "rb");
    if (!f) { out[0] = 0; return; }
    size_t r = fread(out, 1, n - 1, f);
    out[r] = 0;
    fclose(f);
}

static char g_dump[8192], g_gold[8192];

static void check_golden(const char *name, uint32_t now)
{
    uint8_t fb[GFX_MAX_BYTES];
    ui_render(&U, fb, now);
    gfx_dump(fb, g_dump, sizeof g_dump);
    read_golden(name, g_gold, sizeof g_gold);
    /* the golden files end with an extra newline from the Python writer */
    size_t gl = strlen(g_gold);
    while (gl && (g_gold[gl - 1] == '\n')) g_gold[--gl] = 0;
    size_t dl = strlen(g_dump);
    while (dl && (g_dump[dl - 1] == '\n')) g_dump[--dl] = 0;
    g_checks++;
    if (strcmp(g_dump, g_gold) != 0) {
        g_fail++;
        printf("  FAIL golden '%s' differs\n--- firmware ---\n%s\n--- reference ---\n%s\n", name, g_dump, g_gold);
    }
}

static btn_event_t ev(btn_id_t b, btn_evt_type_t t, uint8_t mult) { btn_event_t e = { (uint8_t)b, (uint8_t)t, mult }; return e; }
static void press(btn_id_t b, btn_evt_type_t t, uint32_t now) { btn_event_t e = ev(b, t, 1); ui_event(&U, &e, now); }

static bool pop_cmd(cmd_type_t type, int32_t *arg)
{
    cmd_t c;
    while (cmd_pop(&c)) { if (c.type == type) { if (arg) *arg = c.arg; return true; } }
    return false;
}

/* ---- golden screens ----------------------------------------------------------------------------------- */
static void test_golden_static(void)
{
    setup();
    U.scr = SCR_SPLASH; V.state = SUP_BOOT; check_golden("splash", 0);
    U.scr = SCR_PD_WAIT; V.state = SUP_PD_WAIT; check_golden("pd_wait", 200);
    U.scr = SCR_PD_DEGRADED; V.state = SUP_OFF; V.pd_v = 9; V.pd_target_v = 12; check_golden("pd_degraded", 0);
    setup(); U.scr = SCR_SET_EDIT; U.edit_val = 320; check_golden("set_edit", 0);
    setup(); U.scr = SCR_CAL_ZERO; U.cal_step = 0; check_golden("cal_zero_a", 0);
    U.cal_step = 1; V.cal_pct = 60; check_golden("cal_zero_b", 0);
    setup(); U.scr = SCR_CAL_POINT; U.cal_preset_c = 183; U.cal_solder = 1; U.cal_step = 0;      /* solder reference screens */
    V.state = SUP_HEAT; V.temp_c = 150; V.setpoint_c = 160; V.user_setpoint_c = 160; check_golden("cal_solder_heat", 0);
    U.cal_preset_c = 219; U.cal_solder = 2; V.state = SUP_REG; V.temp_c = 190; V.setpoint_c = 190; V.user_setpoint_c = 190;
    check_golden("cal_solder_ready", 0);
    setup(); U.scr = SCR_WARN; U.warn_kind = WARN_EEPROM; check_golden("warn_eeprom", 0);
    setup(); U.scr = SCR_CONFIRM; U.confirm_id = ui_menu_id_update(); check_golden("update_confirm", 0);
    setup(); U.scr = SCR_UPDATE; V.state = SUP_UPDATE; check_golden("update", 0);
    setup(); U.scr = SCR_FIRST_RUN; U.menu_val = 0; check_golden("tip_select", 0);
    setup(); U.scr = SCR_INFO; U.info_page = 0; V.pd_v = 9; V.pd_good = true; V.duty_pm = 450; V.mcu_temp_c = 31;
    check_golden("info_a", 0);
}

static void test_golden_main(void)
{
    setup(); U.scr = SCR_MAIN;
    V.state = SUP_OFF; V.temp_c = 24; V.user_setpoint_c = 320; check_golden("main_off", 0);
    V.no_tip = true; check_golden("main_notip", 0);
    setup(); U.scr = SCR_MAIN; V.state = SUP_HEAT; V.temp_c = 187; V.setpoint_c = 320; V.user_setpoint_c = 320; V.duty_pm = 850;
    check_golden("main_heating", 0);
    setup(); U.scr = SCR_MAIN; V.state = SUP_REG; V.temp_c = 320; V.setpoint_c = 320; V.duty_pm = 220;
    check_golden("main_ready", 0);
    setup(); U.scr = SCR_MAIN; V.state = SUP_HEAT; V.temp_c = 341; V.setpoint_c = 320; V.duty_pm = 0;
    check_golden("main_cooling", 0);
    setup(); U.scr = SCR_MAIN; V.state = SUP_STBY; V.temp_c = 150; V.setpoint_c = 150; V.duty_pm = 100;
    check_golden("main_standby", 0);
    setup(); U.scr = SCR_MAIN; V.state = SUP_HEAT; V.boost = true; V.temp_c = 352; V.setpoint_c = 370; V.duty_pm = 1000;
    check_golden("main_boost", 0);
    setup(); S.flags |= SET_FLAG_UNIT_F; U.scr = SCR_MAIN; V.state = SUP_REG; V.temp_c = 320; V.setpoint_c = 320; V.duty_pm = 200;
    check_golden("main_f", 0);
}

static void test_golden_faults(void)
{
    setup(); U.scr = SCR_FAULT; V.state = SUP_FAULT;
    U.fault_idx = FAULT_E01_OVERTEMP; check_golden("err_overtemp_a", 0); check_golden("err_overtemp_b", 1500);
    U.fault_idx = FAULT_E02_SENSOR; check_golden("err_sensor_a", 0);
    U.fault_idx = FAULT_E05_POWER; check_golden("err_pd_a", 0);
}

/* ---- navigation ----------------------------------------------------------------------------------------- */
static void test_menu_navigation_golden(void)
{
    setup(); U.scr = SCR_MAIN; V.state = SUP_OFF;
    uint32_t t = 1000;
    press(BTN_OK, BTN_EVT_LONG, t);                          /* long OK opens the menu */
    CHECK_EQ(U.scr, SCR_MENU);
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    press(BTN_UP, BTN_EVT_PRESS, t += 100);
    check_golden("menu_a", t);                               /* cursor on STANDBY DELAY, STANDBY TEMP below */
    press(BTN_OK, BTN_EVT_SHORT, t += 100);                  /* edit the item */
    CHECK_EQ(U.scr, SCR_MENU_EDIT);
    check_golden("menu_edit", t);                            /* "5 MIN" */
    press(BTN_UP, BTN_EVT_PRESS, t += 100);                  /* list: 5 -> 10 */
    press(BTN_OK, BTN_EVT_SHORT, t += 100);                  /* store */
    CHECK_EQ(U.scr, SCR_MENU);
    CHECK_EQ(settings_get()->standby_min, 10);
    /* back to the top and down to UNIT */
    press(BTN_OK, BTN_EVT_LONG, t += 100); CHECK_EQ(U.scr, SCR_MAIN);
    press(BTN_OK, BTN_EVT_LONG, t += 100);
    for (int i = 0; i < 7; i++) press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    check_golden("menu_b", t);                               /* MAX TEMP above, cursor on UNIT */
}

static void test_menu_edit_cancel_and_limits(void)
{
    setup(); U.scr = SCR_MAIN; V.state = SUP_OFF;
    uint32_t t = 1000;
    press(BTN_OK, BTN_EVT_LONG, t);
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100);                /* STANDBY DELAY */
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    for (int i = 0; i < 20; i++) press(BTN_UP, BTN_EVT_PRESS, t += 50);       /* list clamps at the end: 30 */
    press(BTN_OK, BTN_EVT_LONG, t += 100);                   /* cancel */
    CHECK_EQ(U.scr, SCR_MENU);
    CHECK_EQ(settings_get()->standby_min, 5);
    /* UNIT toggles */
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100); press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100); press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100); press(BTN_DOWN, BTN_EVT_PRESS, t += 100);   /* idx 7 = UNIT */
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK_EQ(U.scr, SCR_MENU_EDIT);
    press(BTN_UP, BTN_EVT_PRESS, t += 100);
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK(settings_get()->flags & SET_FLAG_UNIT_F);
    /* the 30 s idle timeout returns to the main screen */
    ui_tick(&U, t + 31000, &IN);
    CHECK_EQ(U.scr, SCR_MAIN);
}

static void test_setpoint_edit(void)
{
    setup(); U.scr = SCR_MAIN; V.state = SUP_REG; V.setpoint_c = 320; V.user_setpoint_c = 320;
    int32_t a;
    press(BTN_UP, BTN_EVT_PRESS, 1000);
    CHECK_EQ(U.scr, SCR_SET_EDIT);
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK_EQ(a, 325);
    btn_event_t e = ev(BTN_UP, BTN_EVT_REPEAT, 2);           /* held: x2 acceleration */
    ui_event(&U, &e, 1600);
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK_EQ(a, 335);
    press(BTN_DOWN, BTN_EVT_PRESS, 1700);
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK_EQ(a, 330);
    ui_tick(&U, 3000, &IN); CHECK_EQ(U.scr, SCR_SET_EDIT);   /* still editing: the timer restarts with input */
    ui_tick(&U, 3800, &IN); CHECK_EQ(U.scr, SCR_MAIN);       /* 2 s without input */
    /* limits */
    setup(); U.scr = SCR_MAIN; V.state = SUP_REG; V.user_setpoint_c = 448;
    press(BTN_UP, BTN_EVT_PRESS, 1000);
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK(a <= 450);
}

static void test_main_buttons(void)
{
    setup(); U.scr = SCR_MAIN; V.state = SUP_REG;
    int32_t a;
    press(BTN_OK, BTN_EVT_SHORT, 1000);
    CHECK(pop_cmd(CMD_HEATER_TOGGLE, &a));
    press(BTN_UP, BTN_EVT_LONG, 2000); CHECK(pop_cmd(CMD_BOOST_TOGGLE, &a));
    press(BTN_DOWN, BTN_EVT_LONG, 3000); CHECK(pop_cmd(CMD_STANDBY_TOGGLE, &a));
    press(BTN_UP, BTN_EVT_COMBO_UD_LONG, 4000); CHECK_EQ(U.scr, SCR_INFO);
    press(BTN_DOWN, BTN_EVT_PRESS, 4100); CHECK_EQ(U.info_page, 1);
    for (int i = 0; i < 10; i++) press(BTN_DOWN, BTN_EVT_PRESS, 4200 + 10u * (uint32_t)i);
    CHECK_EQ(U.info_page, 5);
    uint8_t fb[GFX_MAX_BYTES]; ui_render(&U, fb, 5000);          /* every info page renders without crashing */
    press(BTN_OK, BTN_EVT_LONG, 6000); CHECK_EQ(U.scr, SCR_MAIN);
    /* swapped UP / DOWN */
    cmd_init();
    S.flags |= SET_FLAG_SWAP_UD; U.scr = SCR_MAIN;
    press(BTN_UP, BTN_EVT_PRESS, 7000);
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a));
    CHECK(a < V.user_setpoint_c);                            /* the physical UP button now lowers the setpoint */
}

static void test_forced_screens(void)
{
    setup(); ui_tick(&U, 0, &IN);
    V.state = SUP_BOOT; ui_tick(&U, 10, &IN); CHECK_EQ(U.scr, SCR_SPLASH);
    V.state = SUP_PD_WAIT; ui_tick(&U, 1100, &IN); CHECK_EQ(U.scr, SCR_PD_WAIT);
    V.state = SUP_OFF; V.pd_degraded = true; V.pd_v = 9;
    ui_tick(&U, 2000, &IN); CHECK_EQ(U.scr, SCR_PD_DEGRADED);
    ui_tick(&U, 5100, &IN); CHECK_EQ(U.scr, SCR_MAIN);
    /* faults pre-empt everything, OK acknowledges, then the main screen returns */
    U.scr = SCR_MENU;
    V.state = SUP_FAULT; V.faults_latched = 1u << FAULT_E03_NOHEAT;
    ui_tick(&U, 6000, &IN); CHECK_EQ(U.scr, SCR_FAULT); CHECK_EQ(U.fault_idx, FAULT_E03_NOHEAT);
    cmd_init();
    press(BTN_OK, BTN_EVT_SHORT, 6100);
    int32_t a; CHECK(pop_cmd(CMD_ACK_FAULT, &a));
    V.state = SUP_OFF; V.faults_latched = 0;
    ui_tick(&U, 6200, &IN); CHECK_EQ(U.scr, SCR_MAIN);
    /* EEPROM warning at boot */
    setup(); IN.eeprom_warning = true;
    V.state = SUP_PD_WAIT; ui_tick(&U, 1000, &IN);
    V.state = SUP_OFF; ui_tick(&U, 1100, &IN); CHECK_EQ(U.scr, SCR_WARN);
    ui_tick(&U, 4200, &IN); CHECK_EQ(U.scr, SCR_MAIN);
    /* a refused command shows a message and returns */
    setup(); U.scr = SCR_MAIN; IN.refused = REFUSE_PD;
    ui_tick(&U, 1000, &IN); CHECK_EQ(U.scr, SCR_WARN); CHECK_EQ(U.warn_kind, WARN_REFUSE_PD);
    IN.refused = 0; ui_tick(&U, 3100, &IN); CHECK_EQ(U.scr, SCR_MAIN);
}

static void test_first_run_and_calibration_flow(void)
{
    setup(); V.tip_usable = false; V.tip_ready = false; V.state = SUP_OFF;
    ui_tick(&U, 100, &IN); CHECK_EQ(U.scr, SCR_FIRST_RUN);
    int32_t a;
    press(BTN_OK, BTN_EVT_SHORT, 200);
    CHECK(pop_cmd(CMD_TIP_SELECT, &a)); CHECK_EQ(a, TIP_INDEX_WELLER);
    CHECK_EQ(U.scr, SCR_CAL_ZERO);
    press(BTN_OK, BTN_EVT_SHORT, 300);                       /* start the zero measurement */
    CHECK(pop_cmd(CMD_CAL_ZERO, &a));
    V.cal = CAL_ZERO_RUN; V.cal_pct = 50; ui_tick(&U, 1000, &IN);
    CHECK_EQ(U.cal_step, 1);
    V.cal = CAL_ZERO_DONE; V.tip_usable = true; ui_tick(&U, 3000, &IN);
    CHECK_EQ(U.cal_step, 2);
    ui_tick(&U, 5000, &IN);                                  /* after the "DONE" message: back to the main screen */
    CHECK_EQ(U.scr, SCR_MAIN);

    /* point calibration from the menu */
    setup(); U.scr = SCR_CAL_MENU; U.menu_idx = 1; U.menu_row = 1; U.menu_top = 0;
    press(BTN_OK, BTN_EVT_SHORT, 100); CHECK_EQ(U.scr, SCR_CAL_POINT);
    press(BTN_OK, BTN_EVT_SHORT, 200); CHECK(pop_cmd(CMD_CAL_POINT_CAPTURE, &a));
    V.cal = CAL_POINT_READY; V.cal_temp_c = 299; ui_tick(&U, 3500, &IN);
    CHECK_EQ(U.cal_step, 2); CHECK_EQ(U.cal_ref_c, 299);
    press(BTN_UP, BTN_EVT_PRESS, 3600); press(BTN_UP, BTN_EVT_PRESS, 3700);
    press(BTN_OK, BTN_EVT_SHORT, 3800);
    CHECK(pop_cmd(CMD_CAL_POINT_COMMIT, &a)); CHECK_EQ(a, 301);
    V.cal = CAL_POINT_SAVED; ui_tick(&U, 3900, &IN); CHECK_EQ(U.cal_step, 5);
    ui_tick(&U, 6000, &IN); CHECK_EQ(U.scr, SCR_CAL_MENU);
}

static void test_factory_reset_needs_hold(void)
{
    setup(); U.scr = SCR_MENU; U.menu_idx = 22; U.menu_row = 1; U.menu_top = 21;       /* FACTORY RESET */
    CHECK_STR(ui_menu_name(22), "FACTORY RESET");
    int32_t a;
    press(BTN_OK, BTN_EVT_SHORT, 100); CHECK_EQ(U.scr, SCR_CONFIRM);
    press(BTN_DOWN, BTN_EVT_SHORT, 200); CHECK_EQ(U.scr, SCR_MENU);          /* a short press cancels */
    CHECK(!pop_cmd(CMD_FACTORY_RESET, &a));
    press(BTN_OK, BTN_EVT_SHORT, 300); CHECK_EQ(U.scr, SCR_CONFIRM);
    press(BTN_DOWN, BTN_EVT_PRESS, 310); CHECK_EQ(U.scr, SCR_MENU);          /* UP/DOWN cancel at once */
    press(BTN_OK, BTN_EVT_SHORT, 320); CHECK_EQ(U.scr, SCR_CONFIRM);
    /* the real sequence of a hold: PRESS first, LONG after 800 ms (v1 cancelled on the PRESS) */
    press(BTN_OK, BTN_EVT_PRESS, 400); CHECK_EQ(U.scr, SCR_CONFIRM);
    press(BTN_OK, BTN_EVT_LONG, 1200);
    CHECK(pop_cmd(CMD_FACTORY_RESET, &a)); CHECK_EQ(U.scr, SCR_MAIN);
}

static void test_update_needs_hold(void)
{
    setup(); U.scr = SCR_MENU; U.menu_idx = 20; U.menu_row = 1; U.menu_top = 19;
    CHECK_STR(ui_menu_name(20), "FW UPDATE");
    int32_t a;
    press(BTN_OK, BTN_EVT_SHORT, 100); CHECK_EQ(U.scr, SCR_CONFIRM); CHECK_EQ(U.confirm_id, ui_menu_id_update());
    press(BTN_OK, BTN_EVT_PRESS, 200); press(BTN_OK, BTN_EVT_SHORT, 300);    /* a short OK cancels */
    CHECK_EQ(U.scr, SCR_MENU); CHECK(!pop_cmd(CMD_ENTER_UPDATE, &a));
    press(BTN_OK, BTN_EVT_SHORT, 400); CHECK_EQ(U.scr, SCR_CONFIRM);
    press(BTN_OK, BTN_EVT_PRESS, 500); press(BTN_OK, BTN_EVT_LONG, 1300);
    CHECK(pop_cmd(CMD_ENTER_UPDATE, &a));
    V.state = SUP_UPDATE; ui_tick(&U, 1400, &IN);                            /* the screen follows the state */
    CHECK_EQ(U.scr, SCR_UPDATE);
    press(BTN_OK, BTN_EVT_SHORT, 1500); ui_tick(&U, 1600, &IN);
    CHECK_EQ(U.scr, SCR_UPDATE);                                             /* nothing leaves it */
}

/* all renderable states draw without touching memory outside the framebuffer, and every text fits */
static void test_render_all(void)
{
    uint8_t fb[GFX_BYTES + 8];
    for (int s = 0; s <= SCR_UPDATE; s++) {
        setup(); U.scr = (ui_screen_t)s; U.edit_id = 3; U.fault_idx = 2; U.cal_step = 2; U.menu_idx = 4; U.menu_row = 1; U.menu_top = 3;
        V.state = SUP_HEAT; V.temp_valid = true; V.temp_c = 999;
        memset(fb, 0xEE, sizeof fb);
        ui_render(&U, fb, 12345);
        for (int i = GFX_BYTES; i < GFX_BYTES + 8; i++) CHECK_EQ(fb[i], 0xEE);
    }
    CHECK_EQ(ui_menu_count(), 24);
    for (int i = 0; i < ui_menu_count(); i++) CHECK(gfx_text_width(ui_menu_name(i), 1) <= 78);   /* name fits left of the scroll bar */
}

/* the solder-reference calibration from the calibration menu */
static void test_solder_calibration_flow(void)
{
    setup(); U.scr = SCR_CAL_MENU; V.state = SUP_OFF; V.user_setpoint_c = 300;
    uint32_t t = 1000;
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100); press(BTN_DOWN, BTN_EVT_PRESS, t += 100);          /* ZERO, POINT, SOLDER PB */
    int32_t a;
    cmd_init();
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK_EQ(U.scr, SCR_CAL_POINT); CHECK_EQ(U.cal_preset_c, 183); CHECK_EQ(U.cal_solder, 1);
    CHECK(pop_cmd(CMD_CAL_SOLDER_MODE, &a)); CHECK_EQ(a, 1);                                      /* the cap is raised */
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK_EQ(a, 150);                                       /* starts cold: 150 C */
    cmd_init();
    V.user_setpoint_c = 150; V.setpoint_c = 150;
    press(BTN_UP, BTN_EVT_PRESS, t += 100);                                                       /* UP steps the setpoint */
    CHECK(pop_cmd(CMD_SET_SETPOINT, &a)); CHECK_EQ(a, 155);
    cmd_init();
    press(BTN_OK, BTN_EVT_SHORT, t += 100);                                                       /* heater off: OK starts heating */
    CHECK(pop_cmd(CMD_HEATER_TOGGLE, &a));
    CHECK_EQ(U.cal_step, 0);
    cmd_init();
    V.state = SUP_HEAT;
    press(BTN_OK, BTN_EVT_SHORT, t += 100);                                                       /* not stable yet: nothing is captured */
    CHECK(!pop_cmd(CMD_CAL_POINT_CAPTURE, &a)); CHECK_EQ(U.cal_step, 0);
    V.state = SUP_REG;
    press(BTN_OK, BTN_EVT_SHORT, t += 100);                                                       /* READY: capture at the melt */
    CHECK(pop_cmd(CMD_CAL_POINT_CAPTURE, &a)); CHECK_EQ(U.cal_step, 1);
    V.cal = CAL_POINT_READY; V.cal_temp_c = 241;
    ui_tick(&U, t += 100, &IN);
    CHECK_EQ(U.cal_step, 2); CHECK_EQ(U.cal_ref_c, 183);                                          /* the reference is the solder's, not the reading */
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100); CHECK_EQ(U.cal_ref_c, 182);                         /* 60/40 melts a little higher/lower: adjustable */
    press(BTN_UP, BTN_EVT_PRESS, t += 100);
    press(BTN_OK, BTN_EVT_PRESS, t += 100); CHECK_EQ(U.cal_ref_c, 183);                           /* pressing OK is not a DOWN press */
    cmd_init();
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK(pop_cmd(CMD_CAL_POINT_COMMIT, &a)); CHECK_EQ(a, 183);
    cmd_init();
    press(BTN_OK, BTN_EVT_LONG, t += 100);                                                        /* leaving drops the raised cap again */
    CHECK_EQ(U.scr, SCR_CAL_MENU);
    CHECK(pop_cmd(CMD_CAL_SOLDER_MODE, &a)); CHECK_EQ(a, 0);
    /* lead-free is the next entry; a plain POINT calibration still takes the reference from the reading */
    press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
    cmd_init();
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK_EQ(U.cal_preset_c, 219); CHECK_EQ(U.cal_solder, 2);
    press(BTN_OK, BTN_EVT_LONG, t += 100);
    press(BTN_UP, BTN_EVT_PRESS, t += 100); press(BTN_UP, BTN_EVT_PRESS, t += 100);
    press(BTN_OK, BTN_EVT_SHORT, t += 100);
    CHECK_EQ(U.scr, SCR_CAL_POINT); CHECK_EQ(U.cal_preset_c, 0);
}

/* the same fixtures against the 64x32 layout and its golden files */
static void test_golden_static_64(void) { use_panel(1); test_golden_static(); use_panel(0); }
static void test_golden_main_64(void) { use_panel(1); test_golden_main(); use_panel(0); }
static void test_golden_faults_64(void) { use_panel(1); test_golden_faults(); use_panel(0); }
static void test_menu_navigation_golden_64(void) { use_panel(1); test_menu_navigation_golden(); use_panel(0); }
static void test_menu_edit_cancel_and_limits_64(void) { use_panel(1); test_menu_edit_cancel_and_limits(); use_panel(0); }
static void test_solder_calibration_flow_64(void) { use_panel(1); test_solder_calibration_flow(); use_panel(0); }
static void test_first_run_and_calibration_flow_64(void) { use_panel(1); test_first_run_and_calibration_flow(); use_panel(0); }

/* every screen on the 64x32 panel stays inside the buffer, text never leaves the 64 columns, and the menu windows scroll right */
static void test_render_all_64(void)
{
    use_panel(1);
    uint8_t fb[GFX_MAX_BYTES + 8];
    for (int s = 0; s <= SCR_UPDATE; s++) {
        for (int step = 0; step < 6; step++) {
            setup(); U.scr = (ui_screen_t)s; U.edit_id = 3; U.fault_idx = (uint8_t)(step % 8); U.cal_step = (uint8_t)step; U.menu_idx = 4;
            U.menu_row = 1; U.menu_top = 3; U.info_page = (uint8_t)step; U.warn_kind = (uint8_t)(1 + step); U.menu_val = step & 1;
            V.state = SUP_HEAT; V.temp_valid = true; V.temp_c = 999;
            memset(fb, 0xEE, sizeof fb);
            ui_render(&U, fb, 12345u + 400u * (uint32_t)step);
            for (int i = gfx_bytes(); i < gfx_bytes() + 8; i++) CHECK_EQ(fb[i], 0xEE);
        }
    }
    for (int i = 0; i < ui_menu_count(); i++) CHECK(gfx_text_width(ui_menu_name(i), 1) <= 78);
    /* menu list on 4 rows: walking down keeps the cursor row and scroll window consistent for every item */
    setup(); U.scr = SCR_MAIN; V.state = SUP_OFF;
    uint32_t t = 1000;
    press(BTN_OK, BTN_EVT_LONG, t);
    for (int i = 1; i < ui_menu_count(); i++) {
        press(BTN_DOWN, BTN_EVT_PRESS, t += 100);
        CHECK_EQ(U.menu_idx, i);
        CHECK(U.menu_row <= 3);
        CHECK_EQ(U.menu_top + U.menu_row, i);
    }
    for (int i = ui_menu_count() - 1; i > 0; i--) {
        press(BTN_UP, BTN_EVT_PRESS, t += 100);
        CHECK_EQ(U.menu_top + U.menu_row, i - 1);
    }
    CHECK_EQ(U.menu_top, 0); CHECK_EQ(U.menu_row, 0);
    use_panel(0);
}

int main(void)
{
    RUN(test_golden_static_64); RUN(test_golden_main_64); RUN(test_golden_faults_64);
    RUN(test_menu_navigation_golden_64); RUN(test_menu_edit_cancel_and_limits_64);
    RUN(test_first_run_and_calibration_flow_64); RUN(test_render_all_64); RUN(test_solder_calibration_flow_64);
    RUN(test_golden_static); RUN(test_golden_main); RUN(test_golden_faults);
    RUN(test_menu_navigation_golden); RUN(test_menu_edit_cancel_and_limits);
    RUN(test_setpoint_edit); RUN(test_main_buttons); RUN(test_forced_screens);
    RUN(test_first_run_and_calibration_flow); RUN(test_factory_reset_needs_hold); RUN(test_update_needs_hold); RUN(test_render_all); RUN(test_solder_calibration_flow);
    TEST_DONE();
}
