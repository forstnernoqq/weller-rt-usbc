/* End-to-end: the complete firmware (app_init + the scheduler) against the simulated world. */
#undef HEATER_ENABLED
#define HEATER_ENABLED 1
#include "../src/drv/heater.c"
#include "test.h"
#include "../src/app/app.h"
#include "../src/app/ui/ui.h"
#include "../src/app/supervisor.h"
#include "../src/app/control.h"
#include "../src/app/cli.h"
#include "../src/app/power_mgr.h"
#include "../src/drv/ssd1306.h"
#include "../src/drv/flash_store.h"
#include "../src/svc/fault.h"
#include "../src/svc/settings.h"
#include "../src/bsp/gpio.h"
#include "../src/bsp/clock.h"
#include "../src/sim/sim_core.h"
#include "../src/sim/sim_hw.h"
#include "../src/sim/sim_world.h"

/* the physical keys with the default settings (SWAP +/- = ON) */
#define KEY_PLUS  BTN_DOWN_BIT
#define KEY_MINUS BTN_UP_BIT

static const ui_t *UI(void) { return (const ui_t *)app_ui_ptr(); }
static void run_s(double s) { sim_world_step_ms((uint32_t)(s * 1000.0)); }
static void tap(uint8_t bits) { sim_world_press(bits, 70); }
static void hold_ok(void) { sim_world_press(BTN_OK_BIT, 900); }

/* the panel shows what the UI renders; the temperature digits change while it cools, so allow the panel up to 400 ms to catch up
 * (a frame is pushed as two I2C jobs on the 64x32 panel) */
static void check_display_matches_ui(void)
{
    uint8_t want[GFX_MAX_BYTES], got[GFX_MAX_BYTES];
    CHECK_EQ(gfx_bytes(), (int)ssd1306_fb_bytes());
    bool same = false;
    for (int i = 0; i < 40 && !same; i++) {
        ui_render(UI(), want, millis());
        sim_oled_get_region(got, display_variants[ssd1306_variant()].col_start, (uint8_t)gfx_width(), (uint8_t)(gfx_height() / 8));
        same = memcmp(want, got, (size_t)gfx_bytes()) == 0;
        if (!same) run_s(0.01);
    }
    CHECK(same);
}

static void test_boot_and_pd(void)
{
    sim_world_init();
    run_s(0.5);
    CHECK_EQ(sup_view()->state, SUP_BOOT);
    CHECK_EQ(UI()->scr, SCR_SPLASH);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    CHECK(sim_oled_display_on() && sim_oled_charge_pump());
    CHECK(!sim_heater_pin_timer());                          /* the heater pin is low from the start */
    run_s(0.8);
    /* v2: the PD contract is negotiated during the splash already (the sink starts at power-up), so PD_WAIT is short or skipped */
    CHECK(sup_view()->state == SUP_PD_WAIT || sup_view()->state == SUP_OFF);
    run_s(1.5);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK_EQ(sim_requested_mv(), 9000);                      /* default target 9 V */
    CHECK(sup_view()->pd_good);
    CHECK_EQ(UI()->scr, SCR_FIRST_RUN);                      /* first start: tip not set up */
    CHECK(sim_wdg_feeds > 20);                               /* the watchdog is serviced (at most once per control frame) */
    CHECK(strstr(sim_uart_tx_text(), "init done") != NULL);
    CHECK(!sim_heater_pin_timer());
}

static void first_run(void)
{
    tap(BTN_OK_BIT);                                         /* tip type: WELLER RT */
    CHECK_EQ(UI()->scr, SCR_CAL_ZERO);
    tap(BTN_OK_BIT);                                         /* start the zero measurement */
    run_s(4.5);
    CHECK(settings_tip_usable());
    CHECK(!settings_tip_ready());
    CHECK_EQ(UI()->scr, SCR_MAIN);
    CHECK(cal_get()->flags & CAL_F_ZERO);
    CHECK_NEAR(cal_get()->zero_nv, 0, 8000);                 /* offset within 8 uV: noise only */
}

static void test_full_session(void)
{
    test_boot_and_pd();
    sim_plant.uv_per_k = 7.5;                                /* the real tip is less sensitive than the placeholder (10 uV/K) */
    first_run();

    /* first heating: uncalibrated -> limited to 200 C indicated, verification pulse first */
    CHECK_EQ(sup_view()->setpoint_c, 200);                   /* the 300 C default is cut to 200 while uncalibrated... */
    tap(BTN_OK_BIT);
    CHECK_EQ(sup_view()->state, SUP_HEAT);
    run_s(0.7);
    CHECK(sup_view()->verifying);
    CHECK(sim_heater_pin_timer());
    run_s(1.5);
    CHECK(!sup_view()->verifying);                           /* the tip heated up: verified */
    run_s(40);
    CHECK(sup_view()->state == SUP_REG || sup_view()->state == SUP_HEAT);
    CHECK_EQ(sup_view()->state, SUP_REG);
    CHECK(sup_view()->temp_c >= 195 && sup_view()->temp_c <= 205);          /* regulates the INDICATED temperature */
    CHECK(sim_plant.T > 240.0 && sim_plant.T < 275.0);       /* ...which is ~258 C real with the wrong sensitivity */
    check_display_matches_ui();

    /* point calibration from the menu: calibration -> point -> capture -> enter the true temperature -> save */
    hold_ok();
    CHECK_EQ(UI()->scr, SCR_MENU);
    for (int i = 0; i < 15; i++) tap(KEY_MINUS);
    tap(BTN_OK_BIT);
    CHECK_EQ(UI()->scr, SCR_CAL_MENU);
    tap(KEY_MINUS); tap(BTN_OK_BIT);
    CHECK_EQ(UI()->scr, SCR_CAL_POINT);
    tap(BTN_OK_BIT);                                         /* capture (needs READY) */
    run_s(4.0);
    CHECK_EQ(UI()->cal_step, 2);
    const int truth = (int)(sim_plant.T + 0.5);
    for (int i = UI()->cal_ref_c; i < truth; i++) tap(KEY_PLUS);          /* the reference thermometer says: truth */
    tap(BTN_OK_BIT);
    run_s(2.5);
    CHECK_EQ(UI()->scr, SCR_CAL_MENU);
    CHECK(tip_is_measured(tip_get()));
    CHECK(settings_tip_ready());
    hold_ok(); hold_ok();                                    /* back to the main screen */
    CHECK_EQ(UI()->scr, SCR_MAIN);

    /* now the 300 C setpoint is allowed and is reached in real terms */
    run_s(45);
    CHECK_EQ(sup_view()->setpoint_c, 300);
    CHECK_NEAR(sim_plant.T, 300.0, 5.0);
    CHECK_EQ(sup_view()->state, SUP_REG);
    CHECK(sim_plant.max_T < 312.0);                          /* no large overshoot */
    check_display_matches_ui();

    /* lose the tip: fault, heater off at once, never resumes on its own */
    sim_plant.tip_present = false;
    run_s(0.4);
    CHECK_EQ(sup_view()->state, SUP_FAULT);
    CHECK(!sim_heater_pin_timer());
    CHECK_EQ(UI()->scr, SCR_FAULT);
    sim_plant.tip_present = true;
    run_s(5.0);
    CHECK_EQ(sup_view()->state, SUP_OFF);                    /* the auto-clearing fault ends, but heating does not resume */
    CHECK(!sim_heater_pin_timer());
    CHECK(!fault_any_blocking());
}

static void test_power_loss_and_glitch(void)
{
    test_boot_and_pd();
    first_run();
    tap(BTN_OK_BIT);
    run_s(5.0);
    CHECK(sim_heater_pin_timer()); CHECK(sim_q3());
    /* the charger folds back (VH sags below 70 % of the contract): the control ISR switches the heater off at the next frame */
    sim_pd.vbus_mv = 5000;
    sim_world_step_ms(110);
    CHECK(!sim_heater_pin_timer());
    run_s(0.2);
    CHECK_EQ(sup_view()->state, SUP_PD_WAIT);
    CHECK(!sim_q3());
    sim_pd.vbus_mv = 9000;
    run_s(3.0);
    CHECK_EQ(sup_view()->state, SUP_OFF);                    /* back to OFF, not heating */
    CHECK(!sim_heater_pin_timer());
    CHECK(!fault_any_blocking());

    /* an I2C glitch: the display recovers by itself */
    sim_i2c_fail_next(4, I2C_TIMEOUT);
    run_s(3.0);
    CHECK_EQ(ssd1306_state(), OLED_RUN);
    check_display_matches_ui();
    sim_oled_reset();                                        /* the panel loses its state (power glitch) ... */
    run_s(3.5);
    CHECK(sim_oled_display_on());                            /* ...and gets it back from the periodic soft refresh/forced push */
    CHECK(sim_oled_reset_pulses() >= 1);                     /* the boot reset pulse on RES# */
}

/* there is no EEPROM: calibration and settings must survive a power cycle in the MCU flash */
static void test_flash_store_survives_reboot(void)
{
    test_boot_and_pd();
    CHECK(app_store_flash);
    CHECK(!(fault_active_mask() & (1u << FAULT_W01_EEPROM)));  /* a blank store is not an error */
    first_run();                                             /* tip choice + zero calibration */
    CHECK(cal_get()->flags & CAL_F_ZERO);
    CHECK(settings_tip_usable());
    cli_exec("cfg set setpoint 280", millis());
    run_s(15.0);                                             /* settings engine: 3 s delay, 10 s minimum gap between saves; flash write 300 ms later */
    CHECK(!settings_save_pending());
    CHECK(flash_store_stats()->commits > 0); CHECK_EQ(flash_store_stats()->errors, 0);
    CHECK_EQ(sim_flash_violations, 0);
    const int32_t zero = cal_get()->zero_nv;

    sim_world_boot();                                        /* power cycle: RAM is gone, the flash stays */
    run_s(0.5);
    CHECK(cal_get()->flags & CAL_F_ZERO); CHECK_EQ(cal_get()->zero_nv, zero);
    CHECK(settings_tip_usable());
    CHECK_EQ(settings_get()->setpoint_c, 280);
    CHECK_EQ(counters_get()->boots, 2);
    sim_uart_tx_clear();
    cli_exec("store", millis());
    CHECK(strstr(sim_uart_tx_text(), "settings in MCU flash") != NULL);
}

/* the tip in 100 C water: "cal point" builds a measured profile (selects it, lifts the 200 C cap); "tip" shows the points */
static void test_console_point_calibration(void)
{
    test_boot_and_pd();
    first_run();
    CHECK(!sup_view()->tip_ready);                           /* zero only: setpoint capped at 200 C indicated */
    sim_uart_tx_clear();
    cli_exec("tip", millis());
    CHECK(strstr(sim_uart_tx_text(), "WELLER RT") != NULL); CHECK(strstr(sim_uart_tx_text(), "linear") != NULL);
    sim_plant.T = 100.0; sim_plant.Ta = 100.0;               /* hold the plant at 100 C (the tip sits in boiling water) */
    run_s(1.0);
    sim_uart_tx_clear();
    cli_exec("cal point 100", millis());
    CHECK(strstr(sim_uart_tx_text(), "point 100 C stored") != NULL);
    run_s(0.5);
    CHECK(sup_view()->tip_ready);                            /* the measured profile is active: the cap is lifted */
    CHECK(tip_is_measured(tip_get()));
    sim_uart_tx_clear();
    cli_exec("tip", millis());
    CHECK(strstr(sim_uart_tx_text(), "MEASURED") != NULL); CHECK(strstr(sim_uart_tx_text(), "point 1:") != NULL);
    CHECK_NEAR(sup_view()->temp_c, 100, 3);                  /* the water now reads 100 C */
    sim_plant.Ta = 25.0;
}

/* solder-reference calibration end to end: the setpoint cap is lifted while the screen is open, the capture stores the solder's point,
 * the measured profile then lifts the cap for good */
static void test_solder_calibration(void)
{
    test_boot_and_pd();
    sim_plant.uv_per_k = 7.5;
    first_run();                                             /* zero calibration only: setpoint capped at 200 C */
    CHECK(!sup_view()->tip_ready);
    cli_exec("cfg set setpoint 300", millis());
    run_s(0.3);
    hold_ok();                                               /* menu -> CALIBRATION -> SOLDER PB */
    CHECK_EQ(UI()->scr, SCR_MENU);
    for (int i = 0; i < 15; i++) tap(KEY_MINUS);
    tap(BTN_OK_BIT);
    CHECK_EQ(UI()->scr, SCR_CAL_MENU);
    tap(KEY_MINUS); tap(KEY_MINUS); tap(BTN_OK_BIT);
    CHECK_EQ(UI()->scr, SCR_CAL_POINT); CHECK_EQ(UI()->cal_preset_c, 183);
    run_s(0.3);
    CHECK_EQ(sup_view()->user_setpoint_c, 150);              /* the calibration starts cold */
    tap(BTN_OK_BIT);                                         /* heater off: OK starts it */
    run_s(40);
    CHECK_EQ(sup_view()->state, SUP_REG);
    for (int i = 0; i < 12; i++) tap(KEY_PLUS);            /* step up to 210: only possible with the raised cap */
    run_s(40);
    CHECK_EQ(sup_view()->state, SUP_REG);
    CHECK_EQ(sup_view()->setpoint_c, 210);
    CHECK(!sup_view()->tip_ready);
    tap(BTN_OK_BIT);                                         /* "the solder melts now": capture */
    run_s(4.5);
    CHECK_EQ(UI()->cal_step, 2); CHECK_EQ(UI()->cal_ref_c, 183);
    tap(BTN_OK_BIT);                                         /* confirm 183 C */
    run_s(2.5);
    CHECK(sup_view()->tip_ready);
    CHECK(tip_is_measured(tip_get()));
    CHECK_EQ(tip_get()->n, 1); CHECK_EQ(tip_get()->t_cdeg[0], 18300); CHECK(tip_get()->emf_nv[0] > 500000);
    /* the screen has been left (saved): the raised cap is gone, but the calibrated tip has no cap at all */
    CHECK_EQ(UI()->scr, SCR_CAL_MENU);
    cli_exec("cfg set setpoint 300", millis());
    run_s(2.0);
    CHECK_EQ(sup_view()->setpoint_c, 300);                   /* the 300 C setpoint now works (calibrated tip) */
    sim_uart_tx_clear();
    cli_exec("tip", millis());
    CHECK(strstr(sim_uart_tx_text(), "point 1: 183.00 C") != NULL);
}

/* v2 §3.1: the duty cap keeps the average current below what the contract allows, so a 3 A charger does not fold back */
static void test_source_current_cap(void)
{
    test_boot_and_pd();
    first_run();
    sim_plant.heater_r_ohm = 2.6;                            /* 9 V / 2.6 ohm = 3.5 A peak: more than the 3 A charger gives */
    tap(BTN_OK_BIT);
    run_s(8.0);
    CHECK(!sim_plant.collapsed); CHECK_EQ(sim_plant.pg_drops, 0);
    CHECK(sup_view()->state == SUP_HEAT || sup_view()->state == SUP_REG);
    CHECK(sup_view()->duty_cap_pm <= 3000u * 2000u / 9000u * 898u / 1000u);   /* carrier <= I R / V with R = 2.0 ohm (default) */

    /* the same with a wrong (too high) heater resistance in the settings: the charger folds back, E05, heater off */
    tap(BTN_OK_BIT);
    cli_exec("cfg set heater_r 20000", millis());
    cli_exec("cfg set duty 1000", millis());
    run_s(0.5);
    sim_plant.T = 25.0;                                      /* a cold tip: the regulator asks for full power */
    run_s(0.5);
    tap(BTN_OK_BIT);
    run_s(4.0);
    CHECK(sim_plant.pg_drops >= 1);
    CHECK(fault_count(FAULT_E05_POWER) >= 1);
    CHECK(!sim_heater_pin_timer() || sup_view()->state == SUP_HEAT);
}

/* the update mode from the menu: confirm, the screen, then the reset into the ROM bootloader with the heater and Q3 off */
static void test_update_from_menu(void)
{
    test_boot_and_pd();
    first_run();
    tap(BTN_OK_BIT);                                         /* heating ... */
    run_s(2.0);
    hold_ok();                                               /* menu */
    CHECK_EQ(UI()->scr, SCR_MENU);
    for (int i = 0; i < 20; i++) tap(KEY_MINUS);          /* FW UPDATE */
    CHECK_STR(ui_menu_name(UI()->menu_idx), "FW UPDATE");
    tap(BTN_OK_BIT);
    CHECK_EQ(UI()->scr, SCR_CONFIRM);
    hold_ok();                                               /* refused while heating */
    run_s(0.2);
    CHECK(sup_view()->state != SUP_UPDATE);
    CHECK_EQ(UI()->scr, SCR_WARN);
    CHECK_EQ(sim_bootloader_calls, 0);
    run_s(3.0);
    tap(BTN_OK_BIT);                                         /* heater off */
    run_s(0.5);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    hold_ok();
    for (int i = 0; i < 20; i++) tap(KEY_MINUS);
    tap(BTN_OK_BIT);
    hold_ok();
    run_s(0.2);
    CHECK_EQ(sup_view()->state, SUP_UPDATE);
    CHECK_EQ(UI()->scr, SCR_UPDATE);
    CHECK(!sim_q3()); CHECK(!sim_heater_pin_timer());
    CHECK(sim_led());
    check_display_matches_ui();
    run_s(1.0);
    CHECK_EQ(sim_bootloader_calls, 1);
    CHECK(strstr(sim_uart_tx_text(), "USB update mode") != NULL);
}

/* UP + DOWN held while plugging in (on a PC port without PD): update mode without a working PD source */
static void test_update_boot_combo(void)
{
    sim_world_init();
    sim_pd_plug_plain5v();
    sim_set_buttons(BTN_UP_BIT | BTN_DOWN_BIT);
    sim_world_boot();
    run_s(1.5);
    CHECK_EQ(sim_bootloader_calls, 0);
    run_s(1.5);
    CHECK_EQ(sup_view()->state, SUP_UPDATE);
    CHECK_EQ(sim_bootloader_calls, 1);
    /* released too early: a normal start */
    sim_world_init();
    sim_set_buttons(BTN_UP_BIT | BTN_DOWN_BIT);
    sim_world_boot();
    run_s(0.5);
    sim_set_buttons(0);
    run_s(4.0);
    CHECK_EQ(sim_bootloader_calls, 0);
    CHECK(sup_view()->state != SUP_UPDATE);
    /* the console command */
    sim_world_init();
    run_s(3.0);
    sim_uart_tx_clear();
    cli_exec("update", millis());
    CHECK(strstr(sim_uart_tx_text(), "entering the USB bootloader") != NULL);
    run_s(1.0);
    CHECK_EQ(sim_bootloader_calls, 1);
}

/* a source without PD (5 V only): no heating, a clear message, the update mode still works */
static void test_plain_5v_source(void)
{
    sim_world_init();
    sim_pd_plug_plain5v();
    sim_world_boot();
    run_s(6.0);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK_EQ(power_status()->state, PM_LOW_5V);
    CHECK(!sup_view()->pd_good);
    tap(BTN_OK_BIT); tap(BTN_OK_BIT);                        /* first run screen: tip type, then zero */
    run_s(5.0);
    tap(BTN_OK_BIT);                                         /* heater on: refused */
    run_s(0.1);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(!sim_q3()); CHECK(!sim_heater_pin_timer());
    sim_uart_tx_clear();
    cli_exec("pd", millis());
    CHECK(strstr(sim_uart_tx_text(), "NO_PD") != NULL);
}

/* the heater FET shorts while heating: E09 latches, Q3 opens and stays open */
static void test_stuck_fet(void)
{
    test_boot_and_pd();
    first_run();
    tap(BTN_OK_BIT);
    run_s(3.0);
    CHECK(sim_q3());
    sim_plant.q2_shorted = true;
    run_s(0.2);
    CHECK(!sim_q3());
    CHECK(fault_latched_mask() & (1u << FAULT_E09_FET));
    run_s(1.0);
    CHECK_EQ(sup_view()->state, SUP_FAULT);
    CHECK_EQ(UI()->scr, SCR_FAULT);
    run_s(5.0);
    CHECK(!sim_q3());                                        /* latched: no retry */
    CHECK_EQ(sup_view()->state, SUP_FAULT);
}

/* an open cold-junction NTC makes every sample invalid: no heating */
static void test_open_ntc(void)
{
    test_boot_and_pd();
    first_run();
    sim_plant.ntc_open = true;
    run_s(0.5);
    tap(BTN_OK_BIT);
    run_s(0.5);
    CHECK_EQ(sup_view()->state, SUP_OFF);
    CHECK(!sim_q3());
    sim_uart_tx_clear();
    cli_exec("adc", millis());
    CHECK(strstr(sim_uart_tx_text(), "NTC BAD") != NULL);
}

static void test_console_and_defaults(void)
{
    test_boot_and_pd();
    sim_uart_tx_clear();
    cli_exec("ver", millis());
    CHECK(strstr(sim_uart_tx_text(), "WRT fw") != NULL);
    sim_uart_tx_clear();
    cli_exec("i2c scan", millis());
    CHECK(strstr(sim_uart_tx_text(), "0x3c ACK") != NULL);
    sim_uart_tx_clear();
    cli_exec("pd", millis());
    CHECK(strstr(sim_uart_tx_text(), "READY") != NULL); CHECK(strstr(sim_uart_tx_text(), "PDO 5: 20000 mV") != NULL);
    CHECK(strstr(sim_uart_tx_text(), "above the ceiling") != NULL);
    sim_uart_tx_clear();
    cli_exec("oled stat", millis());
    CHECK(strstr(sim_uart_tx_text(), "state RUN") != NULL);
    sim_uart_tx_clear();
    cli_exec("duty 50", millis());
    CHECK(strstr(sim_uart_tx_text(), "refused") != NULL);    /* open-loop duty is refused (build switch / unlock) */
    cli_exec("cfg set setpoint 280", millis());
    run_s(0.1);
    CHECK_EQ(settings_get()->setpoint_c, 280);
    sim_uart_tx_clear();
    cli_exec("cfg get setpoint", millis());
    CHECK(strstr(sim_uart_tx_text(), "setpoint = 280") != NULL);
    cli_exec("bogus", millis());
    CHECK(strstr(sim_uart_tx_text(), "unknown command") != NULL);
    /* settings are written to the flash in the background */
    run_s(15.0);
    CHECK(!settings_save_pending());
    CHECK(flash_store_stats()->commits > 0);
}

int main(void)
{
    RUN(test_boot_and_pd);
    RUN(test_full_session);
    RUN(test_power_loss_and_glitch);
    RUN(test_flash_store_survives_reboot);
    RUN(test_console_point_calibration);
    RUN(test_solder_calibration);
    RUN(test_source_current_cap);
    RUN(test_update_from_menu);
    RUN(test_update_boot_combo);
    RUN(test_plain_5v_source);
    RUN(test_stuck_fet);
    RUN(test_open_ntc);
    RUN(test_console_and_defaults);
    TEST_DONE();
}
