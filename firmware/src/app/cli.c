#include "cli.h"
#include "cmd.h"
#include "control.h"
#include "power_mgr.h"
#include "supervisor.h"
#include "../config.h"
#include "../lib/fixed.h"
#include "../bsp/clock.h"
#include "../bsp/gpio.h"
#include "../bsp/i2c_bus.h"
#include "../bsp/sys.h"
#include "../bsp/uart.h"
#include "../drv/pd_sink.h"
#include "../drv/flash_store.h"
#include "app.h"
#include "../drv/heater.h"
#include "../drv/tc_sensor.h"
#include "../drv/ssd1306.h"
#include "../svc/calib.h"
#include "../svc/fault.h"
#include "../svc/log.h"
#include "../svc/settings.h"
#include <string.h>
#include <stdarg.h>

static inline int32_t abs_i(int32_t v) { return v < 0 ? -v : v; }

#define LINE_MAX 80
#define ARGS_MAX 10

static char g_line[LINE_MAX];
static uint8_t g_n;
static bool g_unlocked;
static uint32_t g_hold_until;

bool cli_display_hold(uint32_t now) { return g_hold_until != 0 && !time_reached(now, g_hold_until); }

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    char b[128];
    va_list ap;
    va_start(ap, fmt);
    int n = mini_vsnprintf(b, sizeof b - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof b - 3) n = (int)sizeof b - 3;
    b[n++] = '\r'; b[n++] = '\n';
    size_t off = 0;
    const uint32_t t0 = millis();
    while (off < (size_t)n && (millis() - t0) < 100u) off += uart_write(b + off, (size_t)n - off);   /* bounded wait for ring space */
}

static bool parse_int(const char *s, long *v)
{
    bool neg = false; long r = 0; int base = 10;
    if (*s == '-') { neg = true; s++; }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    if (!*s) return false;
    for (; *s; s++) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (base == 16 && *s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (base == 16 && *s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else return false;
        r = r * base + d;
    }
    *v = neg ? -r : r;
    return true;
}

static int split(char *line, char **argv)
{
    int n = 0;
    char *p = line;
    while (*p && n < ARGS_MAX) {
        while (*p == ' ' || *p == '\t') *p++ = 0;
        if (!*p) break;
        argv[n++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
    }
    return n;
}

static bool eq(const char *a, const char *b) { return strcmp(a, b) == 0; }

/* ---- commands ---------------------------------------------------------------------------------- */
static void cmd_help(void)
{
    out("commands: help ver reset status adc tc tip i2c oled store wipe pd heater duty cfg cal fault log unlock update");
    out("  i2c scan|lines|recover | oled init|test <0-8> [n]|raw <hex..>|addr <3c|3d|auto>|var <0-5>|geom|stat");
    out("  pd [9|12] | heater on|off | unlock; duty <permille> [s] | update (USB bootloader, heater must be off)");
    out("  cfg get|set <key> [v] | cal zero|gain <C>|point <C>|cj <cdeg>|reset | fault list|clear | log <0-3>");
}

static void cmd_ver(void)
{
    out("WRT fw %s hw %s (CH32X035G8U6), heater %s%s", FW_VERSION_STR, HW_VERSION_STR, HEATER_ENABLED ? "ENABLED" : "disabled",
        HEATER_DUMMY_LOAD ? " (dummy load)" : "");
    out("PD ceiling %d mV, frame %d us, carrier %u Hz, VREFINT check %s, hardware cutoff %s", PD_MAX_MV, FRAME_US,
        (unsigned)CARRIER_HZ, VREFINT_CHECK ? "on" : "off", HW_CUTOFF ? "on (JP2)" : "off");
}

static void cmd_pd(void)
{
    const pd_sink_status_t *p = pd_sink_status();
    const power_status_t *w = power_status();
    out("pd %s CC%d rev %s, contract %s %u mV %u mA (PDO %u), max wanted %u mV", pd_sink_state_str(p->state), (int)p->cc,
        p->src_rev >= 2 ? "3.0" : "2.0", p->contract ? "yes" : "no", (unsigned)p->contract_mv, (unsigned)p->contract_ma,
        (unsigned)p->contract_pos, (unsigned)p->max_mv);
    for (int i = 0; i < (int)p->n_pdo; i++) {
        if (p->pdo[i].mv) out("  PDO %d: %u mV %u mA%s", i + 1, (unsigned)p->pdo[i].mv, (unsigned)p->pdo[i].ma,
                              p->pdo[i].mv > PD_MAX_MV ? " (above the ceiling)" : "");
        else out("  PDO %d: not a fixed supply (ignored)", i + 1);
    }
    out("caps %u requests %u rejects %u waits %u soft resets %u hard resets rx %u tx fail %u | power %d level %dV target %dV"
        " degraded=%d collapses=%d", (unsigned)p->caps_rx, (unsigned)p->requests, (unsigned)p->rejects, (unsigned)p->waits,
        (unsigned)p->soft_resets, (unsigned)p->hard_resets_rx, (unsigned)p->tx_fail, (int)w->state, (int)w->level_v,
        (int)w->target_v, (int)w->degraded, (int)w->collapses);
}

static void cmd_status(void)
{
    meas_t m; meas_read(&m);
    const sup_view_t *v = sup_view();
    const power_status_t *p = power_status();
    out("state %s  T=%d.%02d C  set=%d  duty=%d pm (cap %d)  valid=%d", sup_state_str(v->state), (int)(m.temp_cdeg / 100),
        (int)(abs_i(m.temp_cdeg % 100)), (int)v->setpoint_c, (int)m.duty_pm, (int)v->duty_cap_pm, (int)m.valid);
    out("pd state %d level %dV (%u mA) target %dV pg=%d degraded=%d collapses=%d  q3=%d vh=%u mV out=%u mV", (int)p->state,
        (int)p->level_v, (unsigned)p->contract_ma, (int)p->target_v, (int)p->pg_good, (int)p->degraded, (int)p->collapses,
        (int)v->q3_on, (unsigned)m.vh_mv, (unsigned)m.out_mv);
    out("interlocks %02x faults active %04lx latched %04lx  oled %s fails %d", (unsigned)v->interlocks,
        (unsigned long)v->faults_active, (unsigned long)v->faults_latched, ssd1306_state_str(ssd1306_state()),
        (int)ssd1306_stats()->fail_count);
}

static void cmd_adc(void)
{
    meas_t m; meas_read(&m);
    out("raw16=%u vdd(vrefint)=%u mV  emf_raw=%ld nV  ntc=%ld.%02ld C%s  vh=%u mV out=%u mV  frames=%lu", (unsigned)m.adc_raw16,
        (unsigned)m.vdda_mv, (long)m.emf_raw_nv, (long)(m.mcu_temp_cdeg / 100), (long)abs_i(m.mcu_temp_cdeg % 100),
        (m.tc_flags & TCF_CJ_BAD) ? " (NTC BAD)" : "", (unsigned)m.vh_mv, (unsigned)m.out_mv, (unsigned long)m.frame);
}

static void cmd_tc(void)
{
    meas_t m; meas_read(&m);
    const tip_profile_t *t = tip_get();
    const cal_t *c = cal_get();
    out("emf_raw=%ld emf_cal=%ld nV  T=%ld.%02ld C  cj=%ld.%02ld C", (long)m.emf_raw_nv, (long)m.emf_nv,
        (long)(m.temp_cdeg / 100), (long)abs_i(m.temp_cdeg % 100), (long)(m.cj_cdeg / 100), (long)abs_i(m.cj_cdeg % 100));
    out("tip %s kind %d n=%d tmax=%d R=%d mohm | cal zero=%ld gain=%ld ppm flags=%x cj_off=%d", t->name, (int)t->kind, (int)t->n,
        (int)t->t_max_c, (int)t->heater_r_mohm, (long)c->zero_nv, (long)c->gain_ppm, (unsigned)c->flags, (int)c->cj_offset_cdeg);
}

static void cmd_i2c_lines(void)
{
    i2c_debug_t d; i2c_debug_read(&d);
    const i2c_stats_t *i = i2c_stats();
    out("SCL=%d SDA=%d (both must read 1 when idle; software I2C on PB4/PB3)", (int)d.scl, (int)d.sda);
    out("i2c ok %lu err %lu nack %lu buserr %lu arlo %lu timeouts %lu recoveries %lu", (unsigned long)i->jobs_ok,
        (unsigned long)i->jobs_err, (unsigned long)i->nack, (unsigned long)i->buserr, (unsigned long)i->arlo,
        (unsigned long)i->timeouts, (unsigned long)i->recoveries);
}

static void cmd_i2c_scan(void)
{
    static i2c_job_t j;
    static const uint8_t zero = 0;
    int found = 0, timeouts = 0, tried = 0;
    for (uint8_t a = 0x08; a < 0x78; a++) {
        wdg_feed();                                         /* a dead bus times out per address: stay below the IWDG limit */
        j = (i2c_job_t){ 0 };
        j.addr7 = a; j.wr = &zero; j.wr_len = 1;
        if (!i2c_submit(&j)) { (void)i2c_wait_idle(20); if (!i2c_submit(&j)) continue; }
        (void)i2c_wait_idle(20);
        tried++;
        if (j.status == I2C_OK) { out("  0x%02x ACK", (unsigned)a); found++; }
        if (j.status == I2C_TIMEOUT && ++timeouts >= 4 && found == 0) {
            out("scan aborted: %d transfers timed out instead of being NACKed -> the bus or the peripheral is stuck", timeouts);
            break;
        }
    }
    out("%d device(s) in %d tries; expect 0x3c or 0x3d (OLED)", found, tried);
    cmd_i2c_lines();
}

static void test_pattern(int n, int arg, uint32_t now)
{
    uint8_t fb[OLED_FB_MAX];
    const int w = ssd1306_width(), pg = ssd1306_pages(), len = (int)ssd1306_fb_bytes();
    memset(fb, 0, sizeof fb);
    switch (n) {
    case 0: memset(fb, 0xFF, (size_t)len); break;                                /* all pixels via RAM */
    case 1: break;                                                               /* clear */
    case 2: for (int i = 0; i < len; i++) fb[i] = (i & 1) ? 0xAA : 0x55; break;
    case 3: for (int i = 0; i < len; i++) fb[i] = (i & 1) ? 0x55 : 0xAA; break;
    case 4: if (arg >= 0 && arg < w) { for (int p = 0; p < pg; p++) fb[p * w + arg] = 0xFF; } break;      /* one column */
    case 5: if (arg >= 0 && arg < pg * 8) { for (int x = 0; x < w; x++) fb[(arg / 8) * w + x] |= (uint8_t)(1u << (arg % 8)); } break;
    case 6:                                                                      /* border of the logical area */
        for (int x = 0; x < w; x++) { fb[x] |= 0x01; fb[(pg - 1) * w + x] |= 0x80; }
        for (int p = 0; p < pg; p++) { fb[p * w] = 0xFF; fb[p * w + w - 1] = 0xFF; }
        break;
    case 9:                                                                      /* a line at every 8th column (long ones every 32) */
        for (int x = 0; x < w; x += 8) for (int p = 0; p < pg; p++) fb[p * w + x] = (x % 32 == 0) ? 0xFF : 0x0F;
        break;
    case 10:                                                                     /* a line at every 8th row (page boundary), 4 px ticks */
        for (int p = 0; p < pg; p++) for (int x = 0; x < w; x++) fb[p * w + x] = (uint8_t)((x % 8 < 4 || x % 32 == 0) ? 0x01 : 0x00);
        break;
    default: break;
    }
    ssd1306_submit_frame(fb);
    g_hold_until = now + 30000u;
}

static void cmd_oled(int argc, char **argv, uint32_t now)
{
    if (argc < 2) { out("oled init|test <0-6|9|10> [n]|raw <hex..>|addr <3c|3d|auto>|var <0-5>|geom <w> <pages> <col> <mux> <com> <off> [seg] [comremap]|stat"); return; }
    long v;
    if (eq(argv[1], "init")) { g_hold_until = 0; ssd1306_reinit(); out("re-initialising the display"); }
    else if (eq(argv[1], "test") && argc >= 3 && parse_int(argv[2], &v)) {
        long arg = 0;
        if (argc >= 4) (void)parse_int(argv[3], &arg);
        if (v == 7) { const uint8_t c[1] = { 0xA5 }; ssd1306_suspend_soft_refresh(now + 30000u); g_hold_until = now + 30000u; (void)ssd1306_send_raw(c, 1); }
        else if (v == 8) { const uint8_t c[1] = { 0xA4 }; ssd1306_suspend_soft_refresh(0); g_hold_until = 0; (void)ssd1306_send_raw(c, 1); }
        else test_pattern((int)v, (int)arg, now);
        out("pattern %ld (holds the display for 30 s; 'oled test 8' releases it)", v);
    } else if (eq(argv[1], "raw")) {
        uint8_t b[24]; int n = 0;
        for (int i = 2; i < argc && n < 24; i++) { if (!parse_int(argv[i][0] == '0' && argv[i][1] == 'x' ? argv[i] : argv[i], &v)) { char t[8]; mini_snprintf(t, sizeof t, "0x%s", argv[i]); if (!parse_int(t, &v)) continue; } b[n++] = (uint8_t)v; }
        out(ssd1306_send_raw(b, (uint8_t)n) ? "sent %d byte(s)" : "busy: %d byte(s) not sent", n);
    } else if (eq(argv[1], "addr") && argc >= 3) {
        if (eq(argv[2], "auto")) ssd1306_set_addr_override(0);
        else { char t[8]; mini_snprintf(t, sizeof t, "0x%s", argv[2]); if (parse_int(t, &v)) ssd1306_set_addr_override((uint8_t)v); }
        out("address override set, re-initialising");
    } else if (eq(argv[1], "var") && argc >= 3 && parse_int(argv[2], &v)) {
        ssd1306_set_variant((uint8_t)v);
        settings_set_display_variant((uint8_t)v, ssd1306_addr());
        out("variant %ld (%s) stored; re-initialising (the UI only draws on 96x16 panels so far)", v, display_variant_name((uint8_t)v));
    } else if (eq(argv[1], "geom") && argc >= 8) {
        long a[8] = { 0, 0, 0, 0, 0, 0, 0xA1, 0xC8 };
        for (int i = 0; i < 8 && i + 2 < argc; i++) (void)parse_int(argv[i + 2], &a[i]);
        display_variant_t d = display_variants[DISPLAY_VARIANT_CUSTOM];
        d.width = (uint8_t)a[0]; d.pages = (uint8_t)a[1]; d.col_start = (uint8_t)a[2]; d.mux = (uint8_t)a[3];
        d.com_pins = (uint8_t)a[4]; d.disp_off = (uint8_t)a[5]; d.seg_remap = (uint8_t)a[6]; d.com_remap = (uint8_t)a[7];
        ssd1306_set_custom(&d);
        out("custom geometry: %dx%d cols from %d mux 0x%02x com 0x%02x off 0x%02x seg 0x%02x comremap 0x%02x (re-initialising; not stored)",
            (int)d.width, (int)d.pages * 8, (int)d.col_start, (unsigned)d.mux, (unsigned)d.com_pins, (unsigned)d.disp_off,
            (unsigned)d.seg_remap, (unsigned)d.com_remap);
    } else if (eq(argv[1], "stat")) {
        const oled_stats_t *s = ssd1306_stats();
        out("geometry %dx%d (frame %d bytes)", (int)ssd1306_width(), (int)ssd1306_pages() * 8, (int)ssd1306_fb_bytes());
        out("state %s addr 0x%02x variant %d pushes %lu soft %lu errors %lu recoveries %lu reinits %lu fails %d",
            ssd1306_state_str(ssd1306_state()), (unsigned)ssd1306_addr(), (int)ssd1306_variant(), (unsigned long)s->pushes,
            (unsigned long)s->soft_refreshes, (unsigned long)s->errors, (unsigned long)s->recoveries, (unsigned long)s->reinits,
            (int)s->fail_count);
        const i2c_stats_t *i = i2c_stats();
        out("i2c ok %lu err %lu nack %lu timeouts %lu recoveries %lu", (unsigned long)i->jobs_ok, (unsigned long)i->jobs_err,
            (unsigned long)i->nack, (unsigned long)i->timeouts, (unsigned long)i->recoveries);
    } else out("bad oled command");
}

static void cmd_cfg(int argc, char **argv, uint32_t now)
{
    if (argc < 3) { out("cfg get|set setpoint standby standby_temp autooff maxtemp pd heater_r power duty source contrast flags"); return; }
    settings_t s = *settings_get();
    const char *k = argv[2];
    long cur = -1;
#define KEY(name, field) if (eq(k, name)) { cur = (long)s.field; ptr = (void *)&s.field; size = (int)sizeof s.field; }
    void *ptr = NULL; int size = 0;
    KEY("setpoint", setpoint_c) KEY("standby", standby_min) KEY("standby_temp", standby_temp_c) KEY("autooff", auto_off_min)
    KEY("maxtemp", max_temp_c) KEY("pd", pd_target_v) KEY("heater_r", heater_r_mohm) KEY("power", power_limit_w)
    KEY("duty", duty_cap_pm) KEY("source", source_max_ma) KEY("contrast", contrast) KEY("flags", flags)
#undef KEY
    if (!ptr) { out("unknown key"); return; }
    if (eq(argv[1], "get")) { out("%s = %ld", k, cur); return; }
    long v;
    if (!eq(argv[1], "set") || argc < 4 || !parse_int(argv[3], &v)) { out("usage: cfg set <key> <value>"); return; }
    if (size == 1) *(uint8_t *)ptr = (uint8_t)v; else *(uint16_t *)ptr = (uint16_t)v;
    settings_update(&s, now);
    out("%s set to %ld (validated, saved in 3 s)", k, v);
}

static void cmd_cal(int argc, char **argv)
{
    if (argc < 2) { out("cal zero | gain <C> | point <C> | cj <cdeg> | reset"); return; }
    meas_t m; meas_read(&m);
    long v;
    if (eq(argv[1], "zero")) { cmd_push(CMD_CAL_ZERO, 0); out("zero calibration started (heater must be off, tip at ambient)"); }
    else if (eq(argv[1], "reset")) { cmd_push(CMD_CAL_RESET, 0); out("calibration reset"); }
    else if (eq(argv[1], "cj") && argc >= 3 && parse_int(argv[2], &v)) { cmd_push(CMD_CAL_CJ_OFFSET, (int32_t)v); out("cold-junction offset %ld cdeg", v); }
    else if (eq(argv[1], "gain") && argc >= 3 && parse_int(argv[2], &v)) {
        cal_t c = *cal_get();
        if (cal_set_gain(&c, tip_get(), (int32_t)v * 100, m.emf_raw_nv, m.cj_cdeg)) {
            cal_store(&c); control_set_cal(cal_get());
            out("gain %ld ppm (single-sample: use it when the tip is stable at %ld C)", (long)c.gain_ppm, v);
        } else out("gain calibration rejected (signal too small or beyond 5 %%)");
    } else if (eq(argv[1], "point") && argc >= 3 && parse_int(argv[2], &v)) {
        tip_profile_t t = *tip_get();
        int32_t total;
        if (cal_point_total_emf(cal_get(), &t, (int32_t)v * 100, m.emf_raw_nv, m.cj_cdeg, &total) &&
            tip_add_point(&t, (int32_t)v * 100, total)) { tip_store_measured(&t); control_set_tip(tip_get()); out("point %ld C stored (%d point(s))", v, (int)t.n); }
        else out("point rejected (not monotonic, or the table is full)");
    } else out("bad cal command");
}

static void cmd_tip(void)
{
    const tip_profile_t *t = tip_get();
    out("active tip %s, kind %d, t_max %d C, %s", t->name, (int)t->kind, (int)t->t_max_c,
        t->kind == TIP_KIND_MEASURED ? "measured profile" : (settings_has_measured_tip() ? "measured profile stored but not selected" : "no measured profile"));
    if (t->kind == TIP_KIND_LINEAR) { out("  linear %lu nV/K", (unsigned long)t->seebeck_nv_per_k); return; }
    for (int i = 0; i < (int)t->n; i++)
        out("  point %d: %d.%02d C  %ld nV (total EMF from 0 C)", i + 1, (int)(t->t_cdeg[i] / 100), (int)(t->t_cdeg[i] % 100), (long)t->emf_nv[i]);
}

static void cmd_fault(int argc, char **argv)
{
    if (argc >= 2 && eq(argv[1], "clear")) { cmd_push(CMD_ACK_FAULT, 0); out("fault acknowledge sent"); return; }
    uint32_t a = fault_active_mask(), l = fault_latched_mask();
    for (int i = 0; i < FAULT_COUNT; i++)
        out("%s %-10s active=%d latched=%d count=%u", fault_code((fault_id_t)i), fault_title((fault_id_t)i), (int)((a >> i) & 1u),
            (int)((l >> i) & 1u), (unsigned)fault_count((fault_id_t)i));
}

void cli_init(void) { g_n = 0; g_unlocked = false; g_hold_until = 0; out("console ready, 'help' lists the commands"); }

void cli_exec(const char *line, uint32_t now)
{
    static char buf[LINE_MAX];                 /* the console is not re-entrant: keep the stack small */
    char *argv[ARGS_MAX];
    strncpy(buf, line, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    int argc = split(buf, argv);
    if (argc == 0) return;
    const char *c = argv[0];
    long v;
    if (eq(c, "help") || eq(c, "?")) cmd_help();
    else if (eq(c, "ver")) cmd_ver();
    else if (eq(c, "reset")) { out("resetting"); sys_reset(); }
    else if (eq(c, "status")) cmd_status();
    else if (eq(c, "adc")) cmd_adc();
    else if (eq(c, "tc")) cmd_tc();
    else if (eq(c, "i2c") && argc >= 2 && eq(argv[1], "scan")) cmd_i2c_scan();
    else if (eq(c, "i2c") && argc >= 2 && eq(argv[1], "lines")) cmd_i2c_lines();
    else if (eq(c, "i2c") && argc >= 2 && eq(argv[1], "recover")) { i2c_recover(); out("bus recovery done"); cmd_i2c_lines(); }
    else if (eq(c, "oled")) cmd_oled(argc, argv, now);
    else if (eq(c, "tip")) cmd_tip();
    else if (eq(c, "wipe")) { settings_factory_reset(now); out("settings, calibration and tip data erased (rewritten in the background)"); }
    else if (eq(c, "store")) {
        const fstore_stats_t *f = flash_store_stats();
        out("settings in MCU flash: record %lu in slot %d, commits %lu erases %lu errors %lu, %s%s", (unsigned long)f->seq,
            (int)f->slot, (unsigned long)f->commits, (unsigned long)f->erases, (unsigned long)f->errors,
            (f->dirty || f->step) ? "write pending" : "saved", f->last_ok ? "" : ", LAST WRITE FAILED");
    }
    else if (eq(c, "update")) {
        if (sup_update_refusal(sup_view()->state) != REFUSE_NONE) out("refused: switch the heater off first");
        else { cmd_push(CMD_ENTER_UPDATE, 0); out("entering the USB bootloader: connect USB to a PC and run tools/flash_usb.sh"); }
    }
    else if (eq(c, "pd") && argc == 1) cmd_pd();
    else if (eq(c, "pd") && argc >= 2 && parse_int(argv[1], &v)) {
        settings_t s = *settings_get(); s.pd_target_v = (uint8_t)v; settings_update(&s, now);
        out("PD target %d V (limited by the build: %d mV)", (int)settings_get()->pd_target_v, PD_MAX_MV);
    } else if (eq(c, "heater") && argc >= 2) {
        const bool off = sup_view()->state == SUP_OFF;
        if ((eq(argv[1], "on") && off) || (eq(argv[1], "off") && !off)) cmd_push(CMD_HEATER_TOGGLE, 0);
        out("heater %s requested", argv[1]);
    } else if (eq(c, "unlock")) { g_unlocked = true; out("open-loop 'duty' enabled until reset"); }
    else if (eq(c, "duty") && argc >= 2 && parse_int(argv[1], &v)) {
        long secs = 5;
        if (argc >= 3) (void)parse_int(argv[2], &secs);
        if (!HEATER_ENABLED) out("refused: firmware built with HEATER_ENABLED=0");
        else if (!g_unlocked) out("refused: type 'unlock' first (open loop, max 10 %% for 10 s)");
        else { cmd_push(CMD_MANUAL_DUTY, (int32_t)((uint32_t)v | ((uint32_t)secs << 16))); out("open-loop duty %ld pm for %ld s requested", v, secs); }
    } else if (eq(c, "cfg")) cmd_cfg(argc, argv, now);
    else if (eq(c, "cal")) cmd_cal(argc, argv);
    else if (eq(c, "fault")) cmd_fault(argc, argv);
    else if (eq(c, "log") && argc >= 2 && parse_int(argv[1], &v)) { log_set_level((int)v); out("log level %ld", v); }
    else out("unknown command, try 'help'");
}

void cli_poll(uint32_t now)
{
    int ch;
    while ((ch = uart_getc()) >= 0) {
        if (ch == '\r' || ch == '\n') {
            if (g_n) { g_line[g_n] = 0; cli_exec(g_line, now); g_n = 0; }
        } else if (ch == 0x7F || ch == 0x08) { if (g_n) g_n--; }
        else if (g_n < LINE_MAX - 1) g_line[g_n++] = (char)ch;
    }
}
