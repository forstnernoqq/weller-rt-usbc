#include "app.h"
#include "cli.h"
#include "cmd.h"
#include "control.h"
#include "led.h"
#include "power_mgr.h"
#include "safety.h"
#include "supervisor.h"
#include "ui/ui.h"
#include "../config.h"
#include "../bsp/adc.h"
#include "../bsp/clock.h"
#include "../bsp/gpio.h"
#include "../bsp/i2c_bus.h"
#include "../bsp/sys.h"
#include "../bsp/tim_frame.h"
#include "../bsp/uart.h"
#include "../drv/flash_store.h"
#include "../drv/buttons.h"
#include "../drv/heater.h"
#include "../drv/tc_sensor.h"
#include "../drv/pd_sink.h"
#include "../drv/ssd1306.h"
#include "../lib/crc16.h"
#include "../svc/fault.h"
#include "../svc/filter.h"
#include "../svc/log.h"
#include "../svc/sched.h"
#include "../svc/settings.h"
#include <string.h>

bool app_store_flash = true;          /* v2 has no EEPROM: settings always live in the MCU flash */
bool app_display_enabled = true;

#define UPDATE_RESET_DELAY_MS 600u    /* SUP_UPDATE: time for the screen and the log line before the reset into the bootloader */
#define BOOT_COMBO_MS        2000u    /* UP + DOWN held from power-up this long: update mode */
#define BOOT_COMBO_WINDOW_MS 4000u

static ui_t g_ui;
static ui_inputs_t g_in;
static sup_env_t g_env;
static meas_t g_meas;
static uint8_t g_fb[OLED_FB_MAX];
static reset_cause_t g_reset;
static uint32_t g_serial32;
static bool g_store_warn, g_blank;
static iir_t g_cj_lp;
static uint32_t g_stby_since;
static uint32_t g_hb_ctrl, g_hb_main;
static uint32_t g_minutes_stored;
static uint32_t g_boot_ms;
static bool g_combo_armed, g_combo_done;
static bool g_boot_requested;

const struct ui_s *app_ui_ptr(void) { return (const struct ui_s *)&g_ui; }

static void log_sink(const char *line, size_t len) { (void)uart_write(line, len); }

void app_systick_1ms(void)
{
    heater_tick_1ms();
    i2c_tick_1ms();
}

/* A flash erase/program stalls the CPU (the code runs from flash). That is harmless while the heater is idle and the PD link is
 * quiet, and while heating only early in the frame, far from the measurement hole (the hole and the ADC start are interrupt driven). */
static bool flash_may_stall(void)
{
    /* interrupts are blocked during a flash operation: never while the PD link is negotiating (GoodCRC is due within ~0.2 ms;
     * the charger would retry, but there is no need to provoke it). A plain 5 V source leaves WAIT_CAPS after 3 s. */
    const pd_sink_state_t ps = pd_sink_status()->state;
    if (ps == PDS_WAIT_CAPS || ps == PDS_WAIT_ACCEPT || ps == PDS_WAIT_PS_RDY) return false;
    const sup_state_t st = sup_view()->state;
    if (st == SUP_OFF || st == SUP_FAULT || st == SUP_PD_WAIT || st == SUP_BOOT) return true;
    if (st == SUP_UPDATE) return false;
    const uint32_t ph = frame_phase_us();
    return ph >= 2000u && ph <= 25000u;
}

/* ------------------------------------------------------------------------------------------- tasks */
static void t_fast(uint32_t now)
{
    power_pd_task(now);                                      /* PD responses are due within ~24 ms */
    flash_store_task(now, flash_may_stall());
    settings_task(now);
    if (app_display_enabled) ssd1306_task(now);
    i2c_poll();                                              /* software I2C: a bounded slice per millisecond */
}

static void t_buttons(uint32_t now)
{
    const uint8_t raw = gpio_buttons_raw();
#if BOOT_UPDATE_HOLD
    /* UP + DOWN held while plugging in: USB update mode (works without a PD charger, e.g. on a PC port) */
    if (!g_combo_done) {
        const uint32_t t = now - g_boot_ms;
        if ((raw & (BTN_UP_BIT | BTN_DOWN_BIT)) != (BTN_UP_BIT | BTN_DOWN_BIT) || t > BOOT_COMBO_WINDOW_MS) g_combo_done = true;
        else if (g_combo_armed && t >= BOOT_COMBO_MS) { g_combo_done = true; cmd_push(CMD_ENTER_UPDATE, 0); }
    }
#endif
    buttons_sample(raw, now);
    btn_event_t e;
    while (buttons_pop(&e)) ui_event(&g_ui, &e, now);
}

static void t_power_sup(uint32_t now)
{
    power_step(now);
    meas_read(&g_meas);
    g_env.now_ms = now;
    g_env.meas = g_meas;
    g_env.pd = *power_status();
    g_env.pd_heat_ok = power_heat_ok(now);
    g_env.display_failed_ms = app_display_enabled ? ssd1306_failed_since_ms() : 0;
    g_env.auto_heat_allowed = (g_reset == RST_POWER || g_reset == RST_PIN);
    sup_step(&g_env);
    safety_slow(now, g_meas.mcu_temp_cdeg, control_frames(), (now - g_boot_ms) > 400u);

    const sup_view_t *v = sup_view();
    gpio_led(led_pattern(v->state, now));
    if (v->state == SUP_UPDATE && !g_boot_requested && (now - v->update_since_ms) >= UPDATE_RESET_DELAY_MS && uart_tx_idle()) {
        g_boot_requested = true;
        sys_enter_bootloader();                              /* does not return on the target */
    }
}

static void t_ui(uint32_t now)
{
    const sup_view_t *v = sup_view();
    const settings_t *s = settings_get();
    const counters_t *cn = counters_get();
    g_in = (ui_inputs_t){
        .view = v, .meas = &g_meas, .pd = power_status(), .settings = s, .cal = cal_get(),
        .display_ok = ssd1306_ready(), .eeprom_warning = g_store_warn, .refused = sup_take_refusal(),
        .reset_cause = sys_reset_cause_str(g_reset), .serial32 = g_serial32, .boots = cn->boots,
        .heater_minutes = cn->heater_minutes, .measured_tip_available = settings_has_measured_tip()
    };
    ui_tick(&g_ui, now, &g_in);

    /* panel power, brightness and orientation follow the state and the settings */
    if (v->blank_display && !g_blank) { ssd1306_sleep(true); g_blank = true; }
    else if (!v->blank_display && g_blank) { ssd1306_sleep(false); g_blank = false; }
    if (v->state == SUP_STBY) { if (g_stby_since == 0) g_stby_since = now ? now : 1u; } else g_stby_since = 0;
    uint8_t level = s->contrast;
    if ((s->flags & SET_FLAG_AUTO_DIM) && g_stby_since != 0 && (now - g_stby_since) > 60000u) level = 0;
    ssd1306_set_contrast_level(level);
    ssd1306_set_flip((s->flags & SET_FLAG_FLIP) != 0);

    if (!cli_display_hold(now)) {
        if (ssd1306_width() != 0) gfx_set_size(ssd1306_width(), ssd1306_pages() * 8);   /* the layout follows the panel variant */
        ui_render(&g_ui, g_fb, now);
        if (gfx_bytes() == (int)ssd1306_fb_bytes()) ssd1306_submit_frame(g_fb);
    }
}

static void t_cli(uint32_t now) { cli_poll(now); }

static void t_wdg(uint32_t now)
{
    (void)now;
    const uint32_t c = control_frames(), m = sup_heartbeat();
    if (c != g_hb_ctrl && m != g_hb_main) {          /* both the control interrupt and the main loop are alive */
        g_hb_ctrl = c; g_hb_main = m;
        wdg_feed();
    }
}

static void t_slow(uint32_t now)
{
    /* cold junction: the NTC at the jack (v2 §4), low-passed, minus the calibrated offset */
    if (g_meas.frame != 0 && !(g_meas.tc_flags & TCF_CJ_BAD)) {
        int32_t lp = iir_update(&g_cj_lp, g_meas.mcu_temp_cdeg, 1);
        control_set_cj_cdeg(lp - cal_get()->cj_offset_cdeg);
    }
    /* heater hours: every 5 minutes (flash wear) */
    const uint32_t minutes = heater_on_ms() / 60000u;
    if (minutes != g_minutes_stored && minutes - g_minutes_stored >= 5u) {
        counters_t c = *counters_get();
        c.heater_minutes += minutes - g_minutes_stored;
        g_minutes_stored = minutes;
        counters_store(&c);
    }
    /* a status line every 2 s while heating */
    static uint8_t div;
    const sup_view_t *v = sup_view();
    if (v->state >= SUP_HEAT && v->state <= SUP_STBY && (++div & 1u) == 0)
        LOGI("ctl", "%s T=%d set=%d duty=%d pd=%dV vh=%u", sup_state_str(v->state), (int)v->temp_c, (int)v->setpoint_c,
             (int)v->duty_pm, (int)v->pd_v, (unsigned)g_meas.vh_mv);
    (void)now;
}

static sched_task_t g_tasks[] = {
    { "fast",    1,    0, t_fast },
    { "buttons", 5,    0, t_buttons },
    { "cli",     10,   0, t_cli },
    { "wdg",     10,   0, t_wdg },
    { "power",   20,   0, t_power_sup },
    { "ui",      100,  0, t_ui },
    { "slow",    1000, 0, t_slow },
};

/* ------------------------------------------------------------------------------------------------ init */
void app_init(void)
{
    sys_boot_mode_clear();                                    /* a stale "bootloader after reset" request must not survive */
    uart_init(115200);
    log_init(log_sink);
    fault_init();
    power_init();                                             /* PD first: the source sends its capabilities right after attach */
    g_reset = sys_reset_cause();
    g_boot_ms = millis();
    g_boot_requested = false;
    g_combo_done = !BOOT_UPDATE_HOLD;
    g_combo_armed = (gpio_buttons_raw() & (BTN_UP_BIT | BTN_DOWN_BIT)) == (BTN_UP_BIT | BTN_DOWN_BIT);
    if (!g_combo_armed) g_combo_done = true;
    LOGI("boot", "WRT fw %s hw %s (CH32X035), reset cause %s, heater %s", FW_VERSION_STR, HW_VERSION_STR,
         sys_reset_cause_str(g_reset), HEATER_ENABLED ? "ENABLED" : "disabled");
    if (g_reset == RST_IWDG || g_reset == RST_BOR) {
        fault_raise(FAULT_I01_WDG);
        LOGW("boot", "unexpected reset: the heater stays off until you switch it on");
    }

    wdg_init();

    /* persistent data: the last 4 KB of the flash */
    i2c_init(400000);
    flash_store_init();
    settings_init(flash_store_ops());
    const load_result_t r = settings_load();
    if (r.corrupted) { LOGW("boot", "stored settings damaged: defaults loaded"); fault_raise(FAULT_W01_EEPROM); g_store_warn = true; }
    else if (r.blank) LOGI("boot", "settings store is blank: first start");
    else LOGI("boot", "settings record %lu", (unsigned long)flash_store_stats()->seq);
    uint8_t uid[12];
    sys_uid(uid);
    g_serial32 = crc32_ieee(uid, sizeof uid);
    counters_t cn = *counters_get();
    cn.boots++;
    cn.last_reset = (uint8_t)g_reset;
    counters_store(&cn);
    g_minutes_stored = heater_on_ms() / 60000u;

    /* OLED: hardware reset (RES# on PB12), then the non-blocking init */
    gpio_oled_reset(true);
    delay_ms(1);
    gpio_oled_reset(false);
    delay_ms(2);
    uint8_t vidx = DISPLAY_VARIANT, vaddr = 0;
    if (settings_get_display_variant(&vidx, &vaddr)) LOGI("boot", "display variant %u from the settings", (unsigned)vidx);
    if (app_display_enabled) ssd1306_start(vidx, settings_get()->contrast, millis());

    /* analog chain, control and heater: the heater output stays low and Q3 off until every interlock holds */
    heater_init();
    control_init();
    control_set_tip(tip_get());
    control_set_cal(cal_get());
    if (!adc_init()) { LOGE("boot", "ADC failed"); fault_raise(FAULT_E08_CONTROL); }
    frame_init(FRAME_US, heater_timing()->t_hole_us, heater_timing()->t_meas_us);
    frame_start();

    power_set_target(settings_get()->pd_target_v);
    buttons_init();
    sup_init();
    ui_init(&g_ui);
    cli_init();
    sched_init(g_tasks, sizeof g_tasks / sizeof g_tasks[0], millis());
    g_hb_ctrl = g_hb_main = 0;
    LOGI("boot", "init done, serial %08lX", (unsigned long)g_serial32);
}

void app_run(void)
{
    sched_run(g_tasks, sizeof g_tasks / sizeof g_tasks[0], millis());
}
