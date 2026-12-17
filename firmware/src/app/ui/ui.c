#include "ui.h"
#include "../../config.h"
#include "../../svc/fault.h"
#include "../../svc/log.h"
#include "../cmd.h"
#include "../../lib/fixed.h"
#include <string.h>

#define DEG "\xC2\xB0"
const char UI_DEG[] = DEG;

#define SPLASH_MS      1000u
#define SETEDIT_MS     2000u
#define MENU_IDLE_MS  30000u
#define WARN_MS        3000u
#define REFUSE_MS      2000u
#define DONE_MS        1500u
#define SOLDER_PB_C     183       /* reference temperatures of the solder calibrations (adjustable before saving) */
#define SOLDER_LF_C     219
#define SOLDER_START_C  150       /* setpoint a solder calibration starts from when the heater is off */

/* ------------------------------------------------------------------------------------------------- */
/* menu model                                                                                         */
/* ------------------------------------------------------------------------------------------------- */
typedef enum { MK_INT = 0, MK_LIST, MK_BOOL, MK_ACTION } menu_kind_t;
typedef enum {
    M_SETPOINT, M_STBY_DELAY, M_STBY_TEMP, M_AUTO_OFF, M_BOOST, M_BOOST_TIME, M_MAX_TEMP, M_UNIT, M_TIP,
    M_HEATER_R, M_POWER_LIMIT, M_DUTY_CAP, M_SOURCE_MAX, M_PD_VOLTAGE, M_AUTO_HEAT, M_CAL, M_BRIGHT, M_FLIP,
    M_AUTO_DIM, M_SWAP, M_UPDATE, M_INFO, M_FACTORY, M_EXIT, M_COUNT,
    /* calibration sub-menu */
    C_ZERO = 100, C_POINT, C_SOLDER_PB, C_SOLDER_LF, C_CJ, C_RESET, C_BACK
} menu_id_t;

typedef struct { const char *name; uint8_t id; uint8_t kind; int16_t min, max, step; } menu_item_t;

static const menu_item_t MENU[M_COUNT] = {
    { "SETPOINT",      M_SETPOINT,    MK_INT,    150, 450, 5 },
    { "STANDBY DELAY", M_STBY_DELAY,  MK_LIST,   0, 0, 0 },
    { "STANDBY TEMP",  M_STBY_TEMP,   MK_INT,    100, 250, 10 },
    { "AUTO OFF",      M_AUTO_OFF,    MK_LIST,   0, 0, 0 },
    { "BOOST",         M_BOOST,       MK_LIST,   0, 0, 0 },
    { "BOOST TIME",    M_BOOST_TIME,  MK_INT,    10, 120, 10 },
    { "MAX TEMP",      M_MAX_TEMP,    MK_INT,    200, 450, 10 },
    { "UNIT",          M_UNIT,        MK_BOOL,   0, 1, 1 },
    { "TIP",           M_TIP,         MK_LIST,   0, 0, 0 },
    { "HEATER R",      M_HEATER_R,    MK_INT,    0, 200, 1 },          /* 0.1 ohm units */
    { "POWER LIMIT",   M_POWER_LIMIT, MK_INT,    0, 60, 1 },
    { "DUTY CAP",      M_DUTY_CAP,    MK_INT,    10, 100, 5 },
    { "SOURCE MAX",    M_SOURCE_MAX,  MK_INT,    500, 6000, 100 },
    { "PD VOLTAGE",    M_PD_VOLTAGE,  MK_LIST,   0, 0, 0 },
    { "AUTO HEAT",     M_AUTO_HEAT,   MK_BOOL,   0, 1, 1 },
    { "CALIBRATION",   M_CAL,         MK_ACTION, 0, 0, 0 },
    { "BRIGHTNESS",    M_BRIGHT,      MK_LIST,   0, 0, 0 },
    { "FLIP 180",      M_FLIP,        MK_BOOL,   0, 1, 1 },
    { "AUTO DIM",      M_AUTO_DIM,    MK_BOOL,   0, 1, 1 },
    { "SWAP +/-",      M_SWAP,        MK_BOOL,   0, 1, 1 },
    { "FW UPDATE",     M_UPDATE,      MK_ACTION, 0, 0, 0 },
    { "INFO",          M_INFO,        MK_ACTION, 0, 0, 0 },
    { "FACTORY RESET", M_FACTORY,     MK_ACTION, 0, 0, 0 },
    { "EXIT",          M_EXIT,        MK_ACTION, 0, 0, 0 },
};

static const menu_item_t CALMENU[] = {
    { "ZERO",        C_ZERO,  MK_ACTION, 0, 0, 0 },
    { "POINT",       C_POINT, MK_ACTION, 0, 0, 0 },
    { "SOLDER PB",   C_SOLDER_PB, MK_ACTION, 0, 0, 0 },   /* leaded: melts at 183 C (63/37) */
    { "SOLDER LF",   C_SOLDER_LF, MK_ACTION, 0, 0, 0 },   /* lead-free: SAC305 melts at 217..220 C */
    { "CJ OFFSET",   C_CJ,    MK_INT,    -100, 100, 5 },     /* 0.01 K units * 10 -> -10.0..+10.0 K in 0.5 K steps */
    { "RESET",       C_RESET, MK_ACTION, 0, 0, 0 },
    { "BACK",        C_BACK,  MK_ACTION, 0, 0, 0 },
};
#define CALMENU_N ((int)(sizeof CALMENU / sizeof CALMENU[0]))

uint8_t ui_menu_id_update(void) { return M_UPDATE; }
int ui_menu_count(void) { return M_COUNT; }
const char *ui_menu_name(int idx) { return (idx >= 0 && idx < M_COUNT) ? MENU[idx].name : ""; }

static const int16_t L_STBY[] = { 0, 1, 2, 3, 5, 10, 15, 20, 30 };
static const int16_t L_OFF[] = { 0, 10, 20, 30, 60 };
static const int16_t L_BOOST[] = { 0, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
static const int16_t L_BRIGHT[] = { 0, 1, 2 };
static const int16_t L_PD[] = { 9, 12, 15 };
static const int16_t L_TIP[] = { 0, 1 };

static const int16_t *list_of(int id, int *n)
{
    switch (id) {
    case M_STBY_DELAY: *n = (int)(sizeof L_STBY / sizeof L_STBY[0]); return L_STBY;
    case M_AUTO_OFF:   *n = (int)(sizeof L_OFF / sizeof L_OFF[0]); return L_OFF;
    case M_BOOST:      *n = (int)(sizeof L_BOOST / sizeof L_BOOST[0]); return L_BOOST;
    case M_BRIGHT:     *n = 3; return L_BRIGHT;
    case M_PD_VOLTAGE: *n = (PD_MAX_MV >= 15000) ? 3 : (PD_MAX_MV >= 12000 ? 2 : 1); return L_PD;
    case M_TIP:        *n = 2; return L_TIP;
    default:           *n = 0; return L_TIP;
    }
}

int ui_to_display_temp(const settings_t *s, int c)
{
    return (s->flags & SET_FLAG_UNIT_F) ? (c * 9 + (c >= 0 ? 2 : -2)) / 5 + 32 : c;
}

static bool unit_f(const settings_t *s) { return (s->flags & SET_FLAG_UNIT_F) != 0; }
static const char *unit_str(const settings_t *s) { return unit_f(s) ? DEG "F" : DEG "C"; }

static int32_t menu_get(const ui_t *ui, int id)
{
    const settings_t *s = ui->in->settings;
    switch (id) {
    case M_SETPOINT: return ui->in->view->user_setpoint_c;
    case M_STBY_DELAY: return s->standby_min;
    case M_STBY_TEMP: return s->standby_temp_c;
    case M_AUTO_OFF: return s->auto_off_min;
    case M_BOOST: return s->boost_delta_c;
    case M_BOOST_TIME: return s->boost_s;
    case M_MAX_TEMP: return s->max_temp_c;
    case M_UNIT: return unit_f(s);
    case M_TIP: return s->tip_index == TIP_INDEX_MEASURED ? 1 : 0;
    case M_HEATER_R: return s->heater_r_mohm / 100;
    case M_POWER_LIMIT: return s->power_limit_w;
    case M_DUTY_CAP: return s->duty_cap_pm / 10;
    case M_SOURCE_MAX: return s->source_max_ma;
    case M_PD_VOLTAGE: return s->pd_target_v;
    case M_AUTO_HEAT: return (s->flags & SET_FLAG_AUTO_HEAT) != 0;
    case M_BRIGHT: return s->contrast;
    case M_FLIP: return (s->flags & SET_FLAG_FLIP) != 0;
    case M_AUTO_DIM: return (s->flags & SET_FLAG_AUTO_DIM) != 0;
    case M_SWAP: return (s->flags & SET_FLAG_SWAP_UD) != 0;
    case C_CJ: return ui->in->cal->cj_offset_cdeg / 10;
    default: return 0;
    }
}

static void set_flag(settings_t *s, uint8_t f, bool on) { if (on) s->flags |= f; else s->flags = (uint8_t)(s->flags & ~f); }

static void menu_apply(ui_t *ui, int id, int32_t v, uint32_t now)
{
    settings_t s = *ui->in->settings;
    switch (id) {
    case M_SETPOINT: cmd_push(CMD_SET_SETPOINT, v); return;
    case M_STBY_DELAY: s.standby_min = (uint8_t)v; break;
    case M_STBY_TEMP: s.standby_temp_c = (int16_t)v; break;
    case M_AUTO_OFF: s.auto_off_min = (uint8_t)v; break;
    case M_BOOST: s.boost_delta_c = (int16_t)v; break;
    case M_BOOST_TIME: s.boost_s = (uint16_t)v; break;
    case M_MAX_TEMP: s.max_temp_c = (int16_t)v; break;
    case M_UNIT: set_flag(&s, SET_FLAG_UNIT_F, v != 0); break;
    case M_TIP: cmd_push(CMD_TIP_SELECT, v ? TIP_INDEX_MEASURED : TIP_INDEX_WELLER); return;
    case M_HEATER_R: s.heater_r_mohm = (uint16_t)(v * 100); break;
    case M_POWER_LIMIT: s.power_limit_w = (uint8_t)v; break;
    case M_DUTY_CAP: s.duty_cap_pm = (uint16_t)(v * 10); break;
    case M_SOURCE_MAX: s.source_max_ma = (uint16_t)v; break;
    case M_PD_VOLTAGE: s.pd_target_v = (uint8_t)v; break;
    case M_AUTO_HEAT: set_flag(&s, SET_FLAG_AUTO_HEAT, v != 0); break;
    case M_BRIGHT: s.contrast = (uint8_t)v; break;
    case M_FLIP: set_flag(&s, SET_FLAG_FLIP, v != 0); break;
    case M_AUTO_DIM: set_flag(&s, SET_FLAG_AUTO_DIM, v != 0); break;
    case M_SWAP: set_flag(&s, SET_FLAG_SWAP_UD, v != 0); break;
    case C_CJ: cmd_push(CMD_CAL_CJ_OFFSET, v * 10); return;
    default: return;
    }
    settings_update(&s, now);
}

/* next value for UP (dir = +1) / DOWN (dir = -1) */
static int32_t menu_step(const menu_item_t *it, int32_t v, int dir, int mult)
{
    if (it->kind == MK_BOOL) return v ? 0 : 1;
    if (it->kind == MK_LIST) {
        int n; const int16_t *l = list_of(it->id, &n);
        if (n <= 0) return v;
        int i = 0;
        for (int k = 0; k < n; k++) if (l[k] == v) i = k;
        i = clamp_i32(i + dir, 0, n - 1);
        return l[i];
    }
    int32_t step = it->step * mult;
    return clamp_i32(v + dir * step, it->min, it->max);
}

static void fmt_value(const ui_t *ui, int id, int32_t v, char *out, size_t n)
{
    const settings_t *s = ui->in->settings;
    char *o = out;
    (void)n;
    switch (id) {
    case M_SETPOINT: case M_STBY_TEMP: case M_MAX_TEMP:
        mini_snprintf(o, n, "%d%s", ui_to_display_temp(s, (int)v), unit_str(s)); break;
    case M_STBY_DELAY: case M_AUTO_OFF:
        if (v == 0) mini_snprintf(o, n, "OFF"); else mini_snprintf(o, n, "%d MIN", (int)v); break;
    case M_BOOST:
        if (v == 0) mini_snprintf(o, n, "OFF");
        else mini_snprintf(o, n, "+%d%s", unit_f(s) ? (int)(v * 9 / 5) : (int)v, unit_str(s));
        break;
    case M_BOOST_TIME: mini_snprintf(o, n, "%d S", (int)v); break;
    case M_UNIT: mini_snprintf(o, n, v ? DEG "F" : DEG "C"); break;
    case M_TIP: mini_snprintf(o, n, v ? "MEASURED" : "WELLER RT"); break;
    case M_HEATER_R:
        if (v == 0) mini_snprintf(o, n, "UNKNOWN"); else mini_snprintf(o, n, "%d.%d OHM", (int)(v / 10), (int)(v % 10)); break;
    case M_POWER_LIMIT: if (v == 0) mini_snprintf(o, n, "DUTY CAP"); else mini_snprintf(o, n, "%d W", (int)v); break;
    case M_DUTY_CAP: mini_snprintf(o, n, "%d%%", (int)v); break;
    case M_SOURCE_MAX: mini_snprintf(o, n, "%d MA", (int)v); break;
    case M_PD_VOLTAGE: mini_snprintf(o, n, "%d V", (int)v); break;
    case M_BRIGHT: mini_snprintf(o, n, v == 0 ? "LOW" : (v == 1 ? "MED" : "HIGH")); break;
    case M_AUTO_HEAT: case M_FLIP: case M_AUTO_DIM: case M_SWAP: mini_snprintf(o, n, v ? "ON" : "OFF"); break;
    case C_CJ: mini_snprintf(o, n, "%s%d.%d K", v < 0 ? "-" : "+", (int)(abs_i32(v) / 10), (int)(abs_i32(v) % 10)); break;
    default: mini_snprintf(o, n, "%d", (int)v); break;
    }
}

/* ------------------------------------------------------------------------------------------------- */
/* state machine                                                                                      */
/* ------------------------------------------------------------------------------------------------- */
void ui_init(ui_t *ui)
{
    memset(ui, 0, sizeof *ui);
    ui->scr = SCR_SPLASH;
}

static void go(ui_t *ui, ui_screen_t s, uint32_t now)
{
    if (ui->scr == SCR_CAL_POINT && s != SCR_CAL_POINT) cmd_push(CMD_CAL_SOLDER_MODE, 0);     /* back to the normal setpoint cap */
    ui->scr = s;
    ui->scr_since = now;
}

static const menu_item_t *cur_items(const ui_t *ui, int *n)
{
    if (ui->scr == SCR_CAL_MENU) { *n = CALMENU_N; return CALMENU; }
    *n = M_COUNT;
    return MENU;
}

static void warn(ui_t *ui, uint8_t kind, uint32_t now, uint32_t ms)
{
    ui->warn_kind = kind;
    ui->warn_until = now + ms;
    if (ui->scr != SCR_WARN) ui->return_scr = ui->scr;
    go(ui, SCR_WARN, now);
}

static bool is_up(const ui_t *ui, int btn)
{
    const bool swap = (ui->in->settings->flags & SET_FLAG_SWAP_UD) != 0;
    return swap ? (btn == BTN_DOWN) : (btn == BTN_UP);
}

static void menu_enter_list(ui_t *ui, ui_screen_t scr, uint32_t now)
{
    ui->menu_idx = 0; ui->menu_row = 0; ui->menu_top = 0;
    go(ui, scr, now);
}

static int menu_rows(void) { return gfx_height() >= 32 ? 4 : 2; }          /* visible list rows follow the panel */

static void menu_move(ui_t *ui, int dir, int n)
{
    int idx = ui->menu_idx + dir;
    if (idx < 0 || idx >= n) return;
    const int rows = menu_rows();
    if (dir > 0) { if (ui->menu_row < rows - 1) ui->menu_row++; }
    else { if (ui->menu_row > 0) ui->menu_row--; }
    ui->menu_idx = (uint8_t)idx;
    ui->menu_top = (uint8_t)(idx - ui->menu_row);
    if (n == 1) ui->menu_row = 0;
}

static void main_event(ui_t *ui, const btn_event_t *e, uint32_t now)
{
    const settings_t *s = ui->in->settings;
    const bool up = is_up(ui, e->btn);
    if (e->btn == BTN_OK) {
        if (e->type == BTN_EVT_SHORT) cmd_push(CMD_HEATER_TOGGLE, 0);
        else if (e->type == BTN_EVT_LONG) { menu_enter_list(ui, SCR_MENU, now); }
        return;
    }
    if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT) {
        int step = 5 * (e->type == BTN_EVT_REPEAT ? e->mult : 1);
        int sp = ui->in->view->user_setpoint_c;
        ui->edit_val = (int16_t)clamp_i32(sp + (up ? step : -step), SETPOINT_MIN_C, s->max_temp_c);
        cmd_push(CMD_SET_SETPOINT, ui->edit_val);
        go(ui, SCR_SET_EDIT, now);
    } else if (e->type == BTN_EVT_LONG) {
        cmd_push(up ? CMD_BOOST_TOGGLE : CMD_STANDBY_TOGGLE, 0);
    } else if (e->type == BTN_EVT_COMBO_UD_LONG) {
        ui->info_page = 0;
        go(ui, SCR_INFO, now);
    }
}

static void start_cal_zero(ui_t *ui, uint32_t now) { ui->cal_step = 0; go(ui, SCR_CAL_ZERO, now); }

/* solder-reference calibration: heat, step the setpoint up until the solder melts, capture, confirm the reference, save */
static void start_cal_solder(ui_t *ui, uint8_t kind, uint32_t now)
{
    ui->cal_solder = kind;
    ui->cal_preset_c = kind == 1 ? SOLDER_PB_C : SOLDER_LF_C;
    ui->cal_step = 0;
    cmd_push(CMD_CAL_SOLDER_MODE, 1);
    if (ui->in->view->state == SUP_OFF) cmd_push(CMD_SET_SETPOINT, SOLDER_START_C);
    go(ui, SCR_CAL_POINT, now);
}

void ui_event(ui_t *ui, const btn_event_t *e, uint32_t now)
{
    if (!ui->in) return;
    if (e->type == BTN_EVT_RELEASE) return;
    ui->last_input = now;
    if (ui->last_activity_cmd == 0 || (now - ui->last_activity_cmd) >= 200u) {   /* don't flood the command queue */
        cmd_push(CMD_ACTIVITY, 0);
        ui->last_activity_cmd = now ? now : 1u;
    }
    const bool up = is_up(ui, e->btn);

    switch (ui->scr) {
    case SCR_MAIN:
        main_event(ui, e, now);
        break;

    case SCR_SET_EDIT:
        if (e->btn == BTN_OK) { if (e->type == BTN_EVT_SHORT || e->type == BTN_EVT_LONG) go(ui, SCR_MAIN, now); }
        else if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT) {
            int step = 5 * (e->type == BTN_EVT_REPEAT ? e->mult : 1);
            ui->edit_val = (int16_t)clamp_i32(ui->edit_val + (up ? step : -step), SETPOINT_MIN_C, ui->in->settings->max_temp_c);
            cmd_push(CMD_SET_SETPOINT, ui->edit_val);
            ui->scr_since = now;
        }
        break;

    case SCR_MENU: case SCR_CAL_MENU: {
        int n; const menu_item_t *items = cur_items(ui, &n);
        if (e->btn == BTN_OK) {
            if (e->type == BTN_EVT_LONG) { go(ui, ui->scr == SCR_CAL_MENU ? SCR_MENU : SCR_MAIN, now); break; }
            if (e->type != BTN_EVT_SHORT) break;
            const menu_item_t *it = &items[ui->menu_idx];
            switch (it->id) {
            case M_EXIT: go(ui, SCR_MAIN, now); break;
            case M_INFO: ui->info_page = 0; ui->return_scr = SCR_MENU; go(ui, SCR_INFO, now); break;
            case M_CAL: menu_enter_list(ui, SCR_CAL_MENU, now); break;
            case M_FACTORY: ui->confirm_id = M_FACTORY; go(ui, SCR_CONFIRM, now); break;
            case M_UPDATE: ui->confirm_id = M_UPDATE; go(ui, SCR_CONFIRM, now); break;
            case C_BACK: menu_enter_list(ui, SCR_MENU, now); break;
            case C_ZERO: start_cal_zero(ui, now); break;
            case C_POINT: ui->cal_step = 0; ui->cal_preset_c = 0; go(ui, SCR_CAL_POINT, now); break;
            case C_SOLDER_PB: start_cal_solder(ui, 1, now); break;
            case C_SOLDER_LF: start_cal_solder(ui, 2, now); break;
            case C_RESET: ui->confirm_id = C_RESET; go(ui, SCR_CONFIRM, now); break;
            default:
                ui->edit_id = it->id;
                ui->menu_val = menu_get(ui, it->id);
                ui->return_scr = ui->scr;
                go(ui, SCR_MENU_EDIT, now);
                break;
            }
        } else if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT) {
            menu_move(ui, up ? -1 : 1, n);
        }
        break;
    }

    case SCR_MENU_EDIT: {
        const menu_item_t *it = NULL;
        for (int i = 0; i < M_COUNT; i++) if (MENU[i].id == ui->edit_id) it = &MENU[i];
        for (int i = 0; i < CALMENU_N; i++) if (CALMENU[i].id == ui->edit_id) it = &CALMENU[i];
        if (!it) { go(ui, SCR_MENU, now); break; }
        if (e->btn == BTN_OK) {
            if (e->type == BTN_EVT_SHORT) { menu_apply(ui, it->id, ui->menu_val, now); go(ui, ui->return_scr, now); }
            else if (e->type == BTN_EVT_LONG) go(ui, ui->return_scr, now);          /* cancel */
        } else if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT) {
            ui->menu_val = menu_step(it, ui->menu_val, up ? 1 : -1, e->type == BTN_EVT_REPEAT ? e->mult : 1);
        }
        break;
    }

    case SCR_CONFIRM:
        if (e->btn == BTN_OK && e->type == BTN_EVT_LONG) {
            if (ui->confirm_id == M_FACTORY) { cmd_push(CMD_FACTORY_RESET, 0); go(ui, SCR_MAIN, now); }
            else if (ui->confirm_id == M_UPDATE) { cmd_push(CMD_ENTER_UPDATE, 0); go(ui, SCR_MAIN, now); }   /* SCR_UPDATE follows the state */
            else { cmd_push(CMD_CAL_RESET, 0); go(ui, SCR_CAL_MENU, now); }
        } else if (e->type == BTN_EVT_SHORT || (e->type == BTN_EVT_PRESS && e->btn != BTN_OK)) {
            /* a short OK or any UP/DOWN cancels. Not the PRESS of OK: every press starts with it, also the long one that confirms
             * (v1 cancelled on it, so "HOLD OK = YES" could never confirm with real buttons) */
            go(ui, ui->confirm_id == C_RESET ? SCR_CAL_MENU : SCR_MENU, now);
        }
        break;

    case SCR_CAL_ZERO:
        if (e->btn == BTN_OK && e->type == BTN_EVT_LONG) { cmd_push(CMD_CAL_CANCEL, 0); go(ui, SCR_CAL_MENU, now); }
        else if (e->btn == BTN_OK && e->type == BTN_EVT_SHORT && ui->cal_step == 0) { cmd_push(CMD_CAL_ZERO, 0); ui->cal_step = 1; }
        break;

    case SCR_CAL_POINT:
        if (e->btn == BTN_OK && e->type == BTN_EVT_LONG) { cmd_push(CMD_CAL_CANCEL, 0); go(ui, SCR_CAL_MENU, now); }
        else if (ui->cal_preset_c != 0 && ui->cal_step == 0) {
            const sup_view_t *v = ui->in->view;
            if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_SHORT) cmd_push(CMD_CAL_SOLDER_MODE, 1);   /* keep the raised cap alive */
            if (e->btn == BTN_OK) {
                if (e->type == BTN_EVT_SHORT) {
                    if (v->state == SUP_OFF) cmd_push(CMD_HEATER_TOGGLE, 0);                              /* start heating */
                    else if (v->state == SUP_REG) { cmd_push(CMD_CAL_POINT_CAPTURE, 0); ui->cal_step = 1; }   /* the solder is melting: capture */
                }
            } else if (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT) {                           /* UP/DOWN step the setpoint */
                const int step = 5 * (e->type == BTN_EVT_REPEAT ? e->mult : 1);
                cmd_push(CMD_SET_SETPOINT, clamp_i32(v->user_setpoint_c + (up ? step : -step), SETPOINT_MIN_C, ui->in->settings->max_temp_c));
            }
        }
        else if (ui->cal_step == 0 && e->btn == BTN_OK && e->type == BTN_EVT_SHORT) { cmd_push(CMD_CAL_POINT_CAPTURE, 0); ui->cal_step = 1; }
        else if (ui->cal_step == 2) {
            if (e->btn == BTN_OK && e->type == BTN_EVT_SHORT) { cmd_push(CMD_CAL_POINT_COMMIT, ui->cal_ref_c); ui->cal_step = 3; }
            else if (e->btn != BTN_OK && (e->type == BTN_EVT_PRESS || e->type == BTN_EVT_REPEAT))      /* OK is not UP/DOWN */
                ui->cal_ref_c = (int16_t)clamp_i32(ui->cal_ref_c + (up ? 1 : -1) * (e->type == BTN_EVT_REPEAT ? e->mult : 1), 50, 500);
        }
        break;

    case SCR_INFO:
        if (e->btn == BTN_OK && e->type == BTN_EVT_LONG) go(ui, ui->return_scr == SCR_MENU ? SCR_MENU : SCR_MAIN, now);
        else if (e->btn != BTN_OK && e->type == BTN_EVT_PRESS) {
            int p = ui->info_page + (up ? -1 : 1);
            ui->info_page = (uint8_t)clamp_i32(p, 0, 5);
        }
        break;

    case SCR_FIRST_RUN:
        if (e->btn == BTN_OK && e->type == BTN_EVT_SHORT) {
            cmd_push(CMD_TIP_SELECT, ui->menu_val ? TIP_INDEX_MEASURED : TIP_INDEX_WELLER);
            start_cal_zero(ui, now);
            ui->first_run_done = true;
        } else if (e->btn == BTN_OK && e->type == BTN_EVT_LONG) { ui->first_run_done = true; go(ui, SCR_MAIN, now); }
        else if (e->btn != BTN_OK && e->type == BTN_EVT_PRESS && ui->in->measured_tip_available) ui->menu_val = ui->menu_val ? 0 : 1;
        break;

    case SCR_WARN:
        if (e->type == BTN_EVT_SHORT || e->type == BTN_EVT_PRESS) go(ui, ui->return_scr, now);
        break;

    case SCR_FAULT:
        if (e->btn == BTN_OK && e->type == BTN_EVT_SHORT) cmd_push(CMD_ACK_FAULT, 0);
        break;

    default:
        break;
    }
}

static uint8_t refuse_to_warn(uint8_t r)
{
    switch (r) {
    case REFUSE_FAULT: return WARN_REFUSE_FAULT;
    case REFUSE_PD: return WARN_REFUSE_PD;
    case REFUSE_TIP_NOT_READY: return WARN_REFUSE_CAL;
    case REFUSE_SENSOR: return WARN_REFUSE_SENSOR;
    case REFUSE_DISPLAY: return WARN_REFUSE_DISPLAY;
    case REFUSE_NOT_OFF: return WARN_REFUSE_NOT_OFF;
    case REFUSE_NOT_STABLE: return WARN_REFUSE_NOT_STABLE;
    default: return WARN_NONE;
    }
}

void ui_tick(ui_t *ui, uint32_t now, const ui_inputs_t *in)
{
    ui->in = in;
    const sup_view_t *v = in->view;

    /* forced screens */
    if (v->state == SUP_UPDATE) { if (ui->scr != SCR_UPDATE) go(ui, SCR_UPDATE, now); return; }
    if (v->state == SUP_FAULT) {
        if (ui->scr != SCR_FAULT) { go(ui, SCR_FAULT, now); }
        const int f = fault_first(v->faults_active | v->faults_latched);
        ui->fault_idx = (uint8_t)(f < 0 ? 0 : f);
        return;
    }
    if (ui->scr == SCR_FAULT) go(ui, SCR_MAIN, now);

    if (v->state == SUP_BOOT) { if (ui->scr != SCR_SPLASH) go(ui, SCR_SPLASH, now); return; }
    if (v->state == SUP_PD_WAIT) { if (ui->scr != SCR_PD_WAIT) go(ui, SCR_PD_WAIT, now); return; }
    if (ui->scr == SCR_SPLASH || ui->scr == SCR_PD_WAIT) {
        go(ui, SCR_MAIN, now);
        if (in->eeprom_warning && !ui->eeprom_warn_shown) { ui->eeprom_warn_shown = true; warn(ui, WARN_EEPROM, now, WARN_MS); ui->return_scr = SCR_MAIN; }
        else if (v->pd_degraded && !ui->degraded_shown) { ui->degraded_shown = true; ui->return_scr = SCR_MAIN; go(ui, SCR_PD_DEGRADED, now); }
    }

    /* timeouts */
    switch (ui->scr) {
    case SCR_PD_DEGRADED:
        if (now - ui->scr_since >= WARN_MS) go(ui, SCR_MAIN, now);
        break;
    case SCR_SET_EDIT:
        if (now - ui->scr_since >= SETEDIT_MS) go(ui, SCR_MAIN, now);
        break;
    case SCR_WARN:
        if (time_reached(now, ui->warn_until)) go(ui, ui->return_scr, now);
        break;
    case SCR_MENU: case SCR_CAL_MENU: case SCR_MENU_EDIT: case SCR_INFO: case SCR_CONFIRM:
        if (now - ui->last_input >= MENU_IDLE_MS) go(ui, SCR_MAIN, now);
        break;
    default:
        break;
    }

    /* refusals of the supervisor */
    if (in->refused) {
        uint8_t w = refuse_to_warn(in->refused);
        if (w) warn(ui, w, now, REFUSE_MS);
    }

    /* calibration progress */
    if (ui->scr == SCR_CAL_ZERO && ui->cal_step == 1) {
        if (v->cal == CAL_ZERO_DONE) { ui->cal_step = 2; ui->scr_since = now; }
        else if (v->cal == CAL_ZERO_FAIL) { ui->cal_step = 3; ui->scr_since = now; }
    } else if (ui->scr == SCR_CAL_ZERO && ui->cal_step >= 2 && now - ui->scr_since >= DONE_MS) {
        cmd_push(CMD_CAL_CANCEL, 0);
        go(ui, ui->first_run_done && !v->tip_ready ? SCR_MAIN : SCR_CAL_MENU, now);
    }
    if (ui->scr == SCR_CAL_POINT) {
        if (ui->cal_step == 1 && v->cal == CAL_POINT_READY) { ui->cal_step = 2; ui->cal_ref_c = ui->cal_preset_c ? ui->cal_preset_c : v->cal_temp_c; }
        else if (ui->cal_step == 1 && v->cal == CAL_POINT_FAIL) { ui->cal_step = 4; ui->scr_since = now; }
        else if (ui->cal_step == 3 && v->cal == CAL_POINT_SAVED) { ui->cal_step = 5; ui->scr_since = now; }
        else if (ui->cal_step == 3 && v->cal == CAL_POINT_FAIL) { ui->cal_step = 4; ui->scr_since = now; }
        else if (ui->cal_step >= 4 && now - ui->scr_since >= DONE_MS) { cmd_push(CMD_CAL_CANCEL, 0); go(ui, SCR_CAL_MENU, now); }
    }

    /* first run: the tip must be chosen and the zero offset calibrated */
    if (ui->scr == SCR_MAIN && !v->tip_usable && v->state == SUP_OFF && !ui->first_run_done) {
        ui->menu_val = 0;
        go(ui, SCR_FIRST_RUN, now);
    }
    if (ui->scr == SCR_FIRST_RUN && v->tip_usable) go(ui, SCR_MAIN, now);
}

/* ------------------------------------------------------------------------------------------------- */
/* rendering                                                                                          */
/* ------------------------------------------------------------------------------------------------- */
static void put_num3(uint8_t *fb, int x, int y, int v, bool valid)
{
    char b[8];
    if (!valid) mini_snprintf(b, sizeof b, "---");
    else mini_snprintf(b, sizeof b, "%3d", v);
    gfx_text(fb, x, y, b, 2);
}

static const char *main_label(const sup_view_t *v, int *trend)
{
    *trend = -1;
    switch (v->state) {
    case SUP_OFF:
        if (v->no_tip) return "NO TIP";
        if (!v->tip_usable) return "NO CAL";
        return "OFF";
    case SUP_HEAT:
        if (v->verifying) { *trend = ICON_UP; return "VERIFY"; }
        if (v->boost) { *trend = ICON_UP; return "BOOST"; }
        if (v->temp_valid && v->temp_c > v->setpoint_c + 5) { *trend = ICON_DOWN; return "COOLING"; }
        *trend = ICON_UP; return "HEATING";
    case SUP_REG: *trend = ICON_EQ; return v->boost ? "BOOST" : "READY";
    case SUP_STBY: *trend = ICON_EQ; return "STANDBY";
    default: return "";
    }
}

#if UI_LAYOUT_96X16
static void render_main(const ui_t *ui, uint8_t *fb)
{
    const sup_view_t *v = ui->in->view;
    const settings_t *s = ui->in->settings;
    int trend;
    const char *label = main_label(v, &trend);
    const bool idle_off = (v->state == SUP_OFF);
    const int sp = idle_off ? v->user_setpoint_c : v->setpoint_c;
    put_num3(fb, 0, 1, ui_to_display_temp(s, v->temp_c), v->temp_valid && !v->no_tip);
    gfx_text(fb, 37, 0, unit_str(s), 1);
    if (trend >= 0) gfx_icon(fb, 38, 10, trend);
    char b[16];
    mini_snprintf(b, sizeof b, "SET %3d", ui_to_display_temp(s, sp));
    gfx_text(fb, 50, 0, b, 1);
    gfx_text(fb, 50, 8, label, 1);
    gfx_vbar(fb, 92, 0, 4, 16, v->duty_pm);
}

static void render_menu_list(const ui_t *ui, uint8_t *fb)
{
    int n; const menu_item_t *items = cur_items(ui, &n);
    for (int r = 0; r < 2; r++) {
        int i = ui->menu_top + r;
        if (i < n) gfx_text(fb, 8, r * 8, items[i].name, 1);
    }
    gfx_icon(fb, 0, ui->menu_row * 8, ICON_RIGHT);
    int th = 16 / n; if (th < 2) th = 2;
    int y = n > 1 ? (ui->menu_idx * (16 - th) * 2 + (n - 1)) / (2 * (n - 1)) : 0;
    gfx_rect(fb, 95, 0, 1, 16);
    gfx_rect(fb, 94, y, 2, th);
}

static void fault_lines(int f, const char **a, const char **b)
{
    *b = "OK = CLEAR";
    switch (f) {
    case FAULT_E01_OVERTEMP: *a = "HEATER OFF"; break;
    case FAULT_E02_SENSOR: *a = "CHECK TIP"; *b = "AUTO CLEARS"; break;
    case FAULT_E03_NOHEAT: *a = "TIP OR HEATER?"; break;
    case FAULT_E04_OVERRANGE: *a = "SENSOR RANGE"; break;
    case FAULT_E05_POWER: *a = "CHECK USB-C PD"; break;
    case FAULT_E06_VDDA: *a = "SUPPLY VOLTAGE"; *b = "AUTO CLEARS"; break;
    case FAULT_E07_MCUHOT: *a = "LET IT COOL"; *b = "AUTO CLEARS"; break;
    case FAULT_E08_CONTROL: *a = "RESTART DEVICE"; *b = "POWER CYCLE"; break;
    default: *a = "FAULT"; break;
    }
}

static void render_warn(const ui_t *ui, uint8_t *fb)
{
    const char *l1 = "", *l2 = "";
    switch (ui->warn_kind) {
    case WARN_EEPROM: l1 = "STORE ERROR"; l2 = "USING DEFAULTS"; break;
    case WARN_REFUSE_FAULT: l1 = "FAULT ACTIVE"; l2 = "OK = CLEAR"; break;
    case WARN_REFUSE_PD: l1 = "NO POWER"; l2 = "WAIT PD GOOD"; break;
    case WARN_REFUSE_CAL: l1 = "TIP NOT READY"; l2 = "MENU: CALIBRATE"; break;
    case WARN_REFUSE_SENSOR: l1 = "NO TIP"; l2 = "CHECK TIP"; break;
    case WARN_REFUSE_DISPLAY: l1 = "DISPLAY ERROR"; l2 = "HEATER LOCKED"; break;
    case WARN_REFUSE_NOT_OFF: l1 = "HEATER MUST"; l2 = "BE OFF"; break;
    case WARN_REFUSE_NOT_STABLE: l1 = "WAIT UNTIL"; l2 = "TEMP IS READY"; break;
    default: break;
    }
    gfx_icon(fb, 0, 0, ICON_WARN);
    gfx_text(fb, 10, 0, l1, 1);
    gfx_text(fb, 0, 8, l2, 1);
}

static void render_info(const ui_t *ui, uint8_t *fb)
{
    const ui_inputs_t *in = ui->in;
    const sup_view_t *v = in->view;
    char a[24], b[24];
    switch (ui->info_page) {
    case 0:
        mini_snprintf(a, sizeof a, "PD %dV  PG:%s", (int)v->pd_v, v->pd_good ? "OK" : "--");
        mini_snprintf(b, sizeof b, "DUTY %d%%  %d" DEG "C", (int)(v->duty_pm / 10), (int)v->mcu_temp_c);
        break;
    case 1:
        mini_snprintf(a, sizeof a, "ADC %5u %uMV", (unsigned)in->meas->adc_raw16, (unsigned)in->meas->vdda_mv);
        mini_snprintf(b, sizeof b, "EMF %dUV", (int)(in->meas->emf_raw_nv / 1000));
        break;
    case 2:
        mini_snprintf(a, sizeof a, "MCU %d  CJ %d", (int)(in->meas->mcu_temp_cdeg / 100), (int)(in->meas->cj_cdeg / 100));
        mini_snprintf(b, sizeof b, "%s", in->settings->tip_index == TIP_INDEX_MEASURED ? "TIP MEASURED" : "TIP WELLER RT");
        break;
    case 3:
        mini_snprintf(a, sizeof a, "FW %s HW %s", FW_VERSION_STR, HW_VERSION_STR);
        mini_snprintf(b, sizeof b, "SN %08lX", (unsigned long)in->serial32);
        break;
    case 4:
        mini_snprintf(a, sizeof a, "BOOTS %u RST %s", (unsigned)in->boots, in->reset_cause ? in->reset_cause : "?");
        mini_snprintf(b, sizeof b, "HEAT %lu MIN", (unsigned long)in->heater_minutes);
        break;
    default:
        mini_snprintf(a, sizeof a, "E1:%u E2:%u E3:%u", (unsigned)fault_count(FAULT_E01_OVERTEMP),
                      (unsigned)fault_count(FAULT_E02_SENSOR), (unsigned)fault_count(FAULT_E03_NOHEAT));
        mini_snprintf(b, sizeof b, "E4:%u E5:%u E8:%u", (unsigned)fault_count(FAULT_E04_OVERRANGE),
                      (unsigned)fault_count(FAULT_E05_POWER), (unsigned)fault_count(FAULT_E08_CONTROL));
        break;
    }
    gfx_text(fb, 0, 0, a, 1);
    gfx_text(fb, 0, 8, b, 1);
}

#endif
static void render64(const ui_t *ui, uint8_t *fb, uint32_t now);

void ui_render(const ui_t *ui, uint8_t *fb, uint32_t now)
{
    gfx_clear(fb);
    if (!ui->in) return;
#if !UI_LAYOUT_96X16
    render64(ui, fb, now);                                           /* v2: the 64x32 panel only (docs/gui_64x32_draft.md) */
}
#else
    if (gfx_height() >= 32) { render64(ui, fb, now); return; }       /* the 64x32 layout (docs/gui_64x32_draft.md) */
    const ui_inputs_t *in = ui->in;
    const sup_view_t *v = in->view;
    const settings_t *s = in->settings;
    char b[24];

    switch (ui->scr) {
    case SCR_SPLASH:
        gfx_text(fb, 4, 1, "WRT", 2);
        mini_snprintf(b, sizeof b, "HW V%s", HW_VERSION_STR);
        gfx_text(fb, 50, 0, b, 1);
        mini_snprintf(b, sizeof b, "FW %s", FW_VERSION_STR);
        gfx_text(fb, 50, 8, b, 1);
        break;

    case SCR_PD_WAIT: {
        static const char SPIN[4] = { '|', '/', '-', '\\' };
        gfx_icon(fb, 0, 0, ICON_BOLT);
        mini_snprintf(b, sizeof b, "PD REQUEST %dV", (int)(v->pd_target_v));
        gfx_text(fb, 8, 0, b, 1);
        gfx_text(fb, 0, 8, "WAITING FOR SRC", 1);
        char sp[2] = { SPIN[(now / 200u) & 3u], 0 };
        gfx_text(fb, 90, 8, sp, 1);
        break;
    }

    case SCR_PD_DEGRADED:
        gfx_icon(fb, 0, 0, ICON_WARN);
        if (v->pd_v < 9) { gfx_text(fb, 10, 0, "SOURCE: 5V ONLY", 1); gfx_text(fb, 0, 8, "NO HEATING", 1); }
        else {
            mini_snprintf(b, sizeof b, "SOURCE: %dV MAX", (int)v->pd_v);
            gfx_text(fb, 10, 0, b, 1);
            gfx_text(fb, 0, 8, "REDUCED POWER", 1);
        }
        break;

    case SCR_MAIN:
        render_main(ui, fb);
        break;

    case SCR_SET_EDIT:
        gfx_text(fb, 0, 4, "SET", 1);
        mini_snprintf(b, sizeof b, "%3d", ui_to_display_temp(s, ui->edit_val));
        gfx_text(fb, 24, 0, b, 2);
        gfx_rect(fb, 24, 15, 36, 1);
        gfx_text(fb, 62, 4, unit_str(s), 1);
        gfx_icon(fb, 80, 1, ICON_UP);
        gfx_icon(fb, 80, 11, ICON_DOWN);
        break;

    case SCR_MENU: case SCR_CAL_MENU:
        render_menu_list(ui, fb);
        break;

    case SCR_MENU_EDIT: {
        const char *name = "";
        for (int i = 0; i < M_COUNT; i++) if (MENU[i].id == ui->edit_id) name = MENU[i].name;
        for (int i = 0; i < CALMENU_N; i++) if (CALMENU[i].id == ui->edit_id) name = CALMENU[i].name;
        gfx_text(fb, 0, 0, name, 1);
        fmt_value(ui, ui->edit_id, ui->menu_val, b, sizeof b);
        gfx_icon(fb, 0, 9, ICON_LEFT);
        gfx_text(fb, (gfx_width() - gfx_text_width(b, 1)) / 2, 8, b, 1);
        gfx_icon(fb, 91, 9, ICON_RIGHT);
        break;
    }

    case SCR_CONFIRM:
        gfx_text(fb, 0, 0, ui->confirm_id == M_FACTORY ? "FACTORY RESET?" : ui->confirm_id == M_UPDATE ? "USB UPDATE?" : "RESET CAL?", 1);
        gfx_text(fb, 0, 8, "HOLD OK = YES", 1);
        break;

    case SCR_UPDATE:
        gfx_text(fb, 0, 0, "USB UPDATE", 1);
        gfx_text(fb, 0, 8, "CONNECT TO PC", 1);
        break;

    case SCR_CAL_ZERO:
        gfx_text(fb, 0, 0, "CAL: ZERO", 1);
        if (ui->cal_step == 0) gfx_text(fb, 0, 8, "TIP AT AMBIENT?", 1);
        else if (ui->cal_step == 1) {
            gfx_hbar(fb, 0, 9, 70, 7, v->cal_pct * 10);
            mini_snprintf(b, sizeof b, "%d%%", (int)v->cal_pct);
            gfx_text(fb, 74, 8, b, 1);
        } else if (ui->cal_step == 2) gfx_text(fb, 0, 8, "DONE", 1);
        else gfx_text(fb, 0, 8, "FAILED: HEATER?", 1);
        break;

    case SCR_CAL_POINT:
        if (ui->cal_step == 0 && ui->cal_preset_c) {                         /* solder reference: heat, step the setpoint, capture at the melt */
            const bool off = (v->state == SUP_OFF);
            mini_snprintf(b, sizeof b, "%s %3d NOW %3d", ui->cal_solder == 1 ? "PB" : "LF", ui_to_display_temp(s, ui->cal_preset_c),
                          ui_to_display_temp(s, v->temp_c));
            gfx_text(fb, 0, 0, b, 1);
            mini_snprintf(b, sizeof b, "SET %3d %s", ui_to_display_temp(s, off ? v->user_setpoint_c : v->setpoint_c),
                          off ? "OK=HEAT" : (v->state == SUP_REG ? "OK=CAL" : "WAIT"));
            gfx_text(fb, 0, 8, b, 1);
            break;
        }
        gfx_text(fb, 0, 0, "CAL: POINT", 1);
        if (ui->cal_step == 0) gfx_text(fb, 0, 8, "READY? OK = GO", 1);
        else if (ui->cal_step == 1) {
            gfx_hbar(fb, 0, 9, 70, 7, v->cal_pct * 10);
            mini_snprintf(b, sizeof b, "%d%%", (int)v->cal_pct);
            gfx_text(fb, 74, 8, b, 1);
        } else if (ui->cal_step == 2) {
            mini_snprintf(b, sizeof b, "REF %d" DEG "C", (int)ui->cal_ref_c);
            gfx_icon(fb, 0, 9, ICON_LEFT);
            gfx_text(fb, (gfx_width() - gfx_text_width(b, 1)) / 2, 8, b, 1);
            gfx_icon(fb, 91, 9, ICON_RIGHT);
        } else if (ui->cal_step == 3) gfx_text(fb, 0, 8, "SAVING...", 1);
        else if (ui->cal_step == 4) gfx_text(fb, 0, 8, "POINT REJECTED", 1);
        else gfx_text(fb, 0, 8, "SAVED", 1);
        break;

    case SCR_FAULT: {
        const char *l1, *l2;
        const int f = ui->fault_idx;
        fault_lines(f, &l1, &l2);
        if (((now / 250u) & 1u) == 0) {                      /* the title blinks at 2 Hz */
            gfx_icon(fb, 0, 0, ICON_WARN);
            mini_snprintf(b, sizeof b, "%s %s", fault_code((fault_id_t)f), fault_title((fault_id_t)f));
            b[14] = 0;
            gfx_text(fb, 10, 0, b, 1);
        }
        gfx_text(fb, 0, 8, ((now / 1500u) & 1u) ? l2 : l1, 1);
        break;
    }

    case SCR_WARN:
        render_warn(ui, fb);
        break;

    case SCR_INFO:
        render_info(ui, fb);
        break;

    default:
        break;
    }

    /* first-run tip selection (S18) */
    if (ui->scr == SCR_FIRST_RUN) {
        gfx_clear(fb);
        gfx_text(fb, 0, 0, "TIP TYPE", 1);
        gfx_icon(fb, 0, 9, ICON_LEFT);
        const char *nm = ui->menu_val ? "MEASURED" : "WELLER RT";
        gfx_text(fb, (gfx_width() - gfx_text_width(nm, 1)) / 2, 8, nm, 1);
        gfx_icon(fb, 91, 9, ICON_RIGHT);
    }
}
#endif

/* ------------------------------------------------------------------------------------------------- */
/* 64x32 layout (10 x 4 characters; docs/gui_64x32_draft.md). Text rows at y = 0, 9, 17, 25.           */
/* ------------------------------------------------------------------------------------------------- */
#define R0 0
#define R1 9
#define R2 17
#define R3 25

/* menu names of at most 9 characters (the list has 55 px between the cursor and the scroll bar) */
static const char *short_name(const menu_item_t *it)
{
    switch (it->id) {
    case M_STBY_DELAY: return "STBY TIME";
    case M_STBY_TEMP: return "STBY TEMP";
    case M_BOOST_TIME: return "BOOST SEC";
    case M_POWER_LIMIT: return "POWER LIM";
    case M_DUTY_CAP: return "DUTY CAP";
    case M_SOURCE_MAX: return "SRC MAX";
    case M_PD_VOLTAGE: return "PD VOLT";
    case M_CAL: return "CALIBRATE";
    case M_BRIGHT: return "BRIGHT";
    case M_FLIP: return "FLIP";
    case M_FACTORY: return "RESET";
    case M_UPDATE: return "UPDATE";
    default: return it->name;
    }
}

static void render64_main(const ui_t *ui, uint8_t *fb)
{
    const sup_view_t *v = ui->in->view;
    const settings_t *s = ui->in->settings;
    int trend;
    const char *label = main_label(v, &trend);
    const bool idle_off = (v->state == SUP_OFF);
    const int sp = idle_off ? v->user_setpoint_c : v->setpoint_c;
    char b[16];
    gfx_text(fb, 0, R0, label, 1);
    if (trend >= 0) gfx_icon(fb, 56, 2, trend);
    put_num3(fb, 0, 9, ui_to_display_temp(s, v->temp_c), v->temp_valid && !v->no_tip);
    gfx_text(fb, 38, 9, unit_str(s), 1);
    mini_snprintf(b, sizeof b, "SET %3d", ui_to_display_temp(s, sp));
    gfx_text(fb, 0, 24, b, 1);
    gfx_hbar(fb, 46, 24, 18, 7, v->duty_pm);
}

static void render64_menu_list(const ui_t *ui, uint8_t *fb)
{
    int n; const menu_item_t *items = cur_items(ui, &n);
    for (int r = 0; r < 4; r++) {
        int i = ui->menu_top + r;
        if (i < n) gfx_text(fb, 7, r * 8, short_name(&items[i]), 1);
    }
    gfx_icon(fb, 0, ui->menu_row * 8, ICON_RIGHT);
    int th = 32 / n; if (th < 3) th = 3;
    int y = n > 1 ? (ui->menu_idx * (32 - th)) / (n - 1) : 0;
    gfx_rect(fb, 63, 0, 1, 32);
    gfx_rect(fb, 62, y, 2, th);
}

static void lines64(uint8_t *fb, const char *l0, const char *l1, const char *l2, const char *l3)
{
    if (l0) gfx_text(fb, 0, R0, l0, 1);
    if (l1) gfx_text(fb, 0, R1, l1, 1);
    if (l2) gfx_text(fb, 0, R2, l2, 1);
    if (l3) gfx_text(fb, 0, R3, l3, 1);
}

/* warning/fault style: icon + title on the first row, three lines below */
static void iconlines64(uint8_t *fb, const char *t, const char *l1, const char *l2, const char *l3)
{
    gfx_icon(fb, 0, 0, ICON_WARN);
    gfx_text(fb, 10, R0, t, 1);
    lines64(fb, NULL, l1, l2, l3);
}

static void fault_lines64(int f, const char **a, const char **b)
{
    *b = "OK = CLEAR";
    switch (f) {
    case FAULT_E01_OVERTEMP: *a = "HEATER OFF"; break;
    case FAULT_E02_SENSOR: *a = "CHECK TIP"; *b = "AUTO CLEAR"; break;
    case FAULT_E03_NOHEAT: *a = "CHK HEATER"; break;
    case FAULT_E04_OVERRANGE: *a = "SENSOR RNG"; break;
    case FAULT_E05_POWER: *a = "CHECK PD"; break;
    case FAULT_E06_VDDA: *a = "SUPPLY V"; *b = "AUTO CLEAR"; break;
    case FAULT_E07_MCUHOT: *a = "COOL DOWN"; *b = "AUTO CLEAR"; break;
    case FAULT_E08_CONTROL: *a = "RESTART"; *b = "UNPLUG PWR"; break;
    default: *a = "FAULT"; break;
    }
}

static void render64_warn(const ui_t *ui, uint8_t *fb)
{
    const char *t = "", *l1 = NULL, *l2 = NULL, *l3 = NULL;
    switch (ui->warn_kind) {
    case WARN_EEPROM: t = "STORE"; l1 = "ERROR"; l2 = "USING"; l3 = "DEFAULTS"; break;
    case WARN_REFUSE_FAULT: t = "FAULT"; l1 = "ACTIVE"; l2 = "OK = CLEAR"; break;
    case WARN_REFUSE_PD: t = "NO POWER"; l1 = "WAIT FOR"; l2 = "PD GOOD"; break;
    case WARN_REFUSE_CAL: t = "TIP NOT"; l1 = "READY"; l2 = "MENU:"; l3 = "CALIBRATE"; break;
    case WARN_REFUSE_SENSOR: t = "NO TIP"; l1 = "CHECK TIP"; break;
    case WARN_REFUSE_DISPLAY: t = "DISPLAY"; l1 = "ERROR"; l2 = "HEATER"; l3 = "LOCKED"; break;
    case WARN_REFUSE_NOT_OFF: t = "HEATER"; l1 = "MUST BE"; l2 = "OFF"; break;
    case WARN_REFUSE_NOT_STABLE: t = "WAIT UNTIL"; l1 = "TEMP IS"; l2 = "READY"; break;
    default: break;
    }
    iconlines64(fb, t, l1, l2, l3);
}

static void render64_info(const ui_t *ui, uint8_t *fb)
{
    const ui_inputs_t *in = ui->in;
    const sup_view_t *v = in->view;
    const char *title;
    char a[16], b[16], c[16], pg[8];
    switch (ui->info_page) {
    case 0:
        title = "POWER";
        mini_snprintf(a, sizeof a, "SRC %dV", (int)v->pd_v);
        mini_snprintf(b, sizeof b, "PG: %s", v->pd_good ? "OK" : "--");
        mini_snprintf(c, sizeof c, "DUTY %d%%", (int)(v->duty_pm / 10));
        break;
    case 1:
        title = "SENSOR";
        mini_snprintf(a, sizeof a, "ADC %u", (unsigned)in->meas->adc_raw16);
        mini_snprintf(b, sizeof b, "VDDA %u", (unsigned)in->meas->vdda_mv);
        mini_snprintf(c, sizeof c, "EMF %d", (int)(in->meas->emf_raw_nv / 1000));
        break;
    case 2:
        title = "TEMP";
        mini_snprintf(a, sizeof a, "MCU %d" DEG "C", (int)(in->meas->mcu_temp_cdeg / 100));
        mini_snprintf(b, sizeof b, "CJ %d" DEG "C", (int)(in->meas->cj_cdeg / 100));
        mini_snprintf(c, sizeof c, "%s", in->settings->tip_index == TIP_INDEX_MEASURED ? "MEASURED" : "WELLER RT");
        break;
    case 3:
        title = "VERSION";
        mini_snprintf(a, sizeof a, "FW %s", FW_VERSION_STR);
        mini_snprintf(b, sizeof b, "HW %s", HW_VERSION_STR);
        mini_snprintf(c, sizeof c, "SN%08lX", (unsigned long)in->serial32);
        break;
    case 4:
        title = "STATS";
        mini_snprintf(a, sizeof a, "BOOTS %u", (unsigned)in->boots);
        mini_snprintf(b, sizeof b, "RST %s", in->reset_cause ? in->reset_cause : "?");
        mini_snprintf(c, sizeof c, "HEAT %luMIN", (unsigned long)in->heater_minutes);
        break;
    default:
        title = "FAULTS";
        mini_snprintf(a, sizeof a, "E1:%u E2:%u", (unsigned)fault_count(FAULT_E01_OVERTEMP), (unsigned)fault_count(FAULT_E02_SENSOR));
        mini_snprintf(b, sizeof b, "E3:%u E4:%u", (unsigned)fault_count(FAULT_E03_NOHEAT), (unsigned)fault_count(FAULT_E04_OVERRANGE));
        mini_snprintf(c, sizeof c, "E5:%u E8:%u", (unsigned)fault_count(FAULT_E05_POWER), (unsigned)fault_count(FAULT_E08_CONTROL));
        break;
    }
    mini_snprintf(pg, sizeof pg, "%d/6", (int)ui->info_page + 1);
    lines64(fb, title, a, b, c);
    gfx_text(fb, 46, R0, pg, 1);
}

static void render64(const ui_t *ui, uint8_t *fb, uint32_t now)
{
    const ui_inputs_t *in = ui->in;
    const sup_view_t *v = in->view;
    const settings_t *s = in->settings;
    char b[24], c[24];

    switch (ui->scr) {
    case SCR_SPLASH:
        gfx_text_centered(fb, 1, "WRT", 2);
        mini_snprintf(b, sizeof b, "HW V%s", HW_VERSION_STR);
        gfx_text_centered(fb, 17, b, 1);
        mini_snprintf(b, sizeof b, "FW %s", FW_VERSION_STR);
        gfx_text_centered(fb, 25, b, 1);
        break;

    case SCR_PD_WAIT: {
        static const char SPIN[4] = { '|', '/', '-', '\\' };
        gfx_icon(fb, 0, 0, ICON_BOLT);
        mini_snprintf(b, sizeof b, "PD %dV", (int)v->pd_target_v);
        gfx_text(fb, 8, R0, b, 1);
        lines64(fb, NULL, "WAITING", "FOR SOURCE", NULL);
        char sp[2] = { SPIN[(now / 200u) & 3u], 0 };
        gfx_text(fb, 58, R3, sp, 1);
        break;
    }

    case SCR_PD_DEGRADED:
        if (v->pd_v < 9) iconlines64(fb, "SOURCE", "5V ONLY", "NO", "HEATING");
        else {
            mini_snprintf(b, sizeof b, "%dV MAX", (int)v->pd_v);
            iconlines64(fb, "SOURCE", b, "REDUCED", "POWER");
        }
        break;

    case SCR_MAIN:
        render64_main(ui, fb);
        break;

    case SCR_SET_EDIT:
        gfx_text(fb, 0, R0, "SETPOINT", 1);
        mini_snprintf(b, sizeof b, "%3d", ui_to_display_temp(s, ui->edit_val));
        gfx_text(fb, 0, 11, b, 2);
        gfx_rect(fb, 0, 26, 36, 1);
        gfx_text(fb, 38, 11, unit_str(s), 1);
        gfx_icon(fb, 53, 4, ICON_UP);
        gfx_icon(fb, 53, 24, ICON_DOWN);
        break;

    case SCR_MENU: case SCR_CAL_MENU:
        render64_menu_list(ui, fb);
        break;

    case SCR_MENU_EDIT: {
        const char *name = "";
        for (int i = 0; i < M_COUNT; i++) if (MENU[i].id == ui->edit_id) name = short_name(&MENU[i]);
        for (int i = 0; i < CALMENU_N; i++) if (CALMENU[i].id == ui->edit_id) name = short_name(&CALMENU[i]);
        gfx_text(fb, 0, R0, name, 1);
        fmt_value(ui, ui->edit_id, ui->menu_val, b, sizeof b);
        gfx_icon(fb, 0, 15, ICON_LEFT);
        gfx_text(fb, (gfx_width() - gfx_text_width(b, 1)) / 2, 14, b, 1);
        gfx_icon(fb, 59, 15, ICON_RIGHT);
        gfx_text(fb, 0, 24, "OK SAVE", 1);
        break;
    }

    case SCR_CONFIRM:
        if (ui->confirm_id == M_FACTORY) lines64(fb, "FACTORY", "RESET?", "HOLD OK", "= YES");
        else if (ui->confirm_id == M_UPDATE) lines64(fb, "USB", "UPDATE?", "HOLD OK", "= YES");
        else lines64(fb, "RESET", "CAL?", "HOLD OK", "= YES");
        break;

    case SCR_UPDATE:
        lines64(fb, "USB", "UPDATE", "CONNECT", "TO PC");
        break;

    case SCR_CAL_ZERO:
        gfx_text(fb, 0, R0, "CAL: ZERO", 1);
        if (ui->cal_step == 0) lines64(fb, NULL, "TIP AT", "AMBIENT?", "OK=START");
        else if (ui->cal_step == 1) {
            gfx_text(fb, 0, R1, "MEASURING", 1);
            gfx_hbar(fb, 0, 18, 36, 8, v->cal_pct * 10);
            mini_snprintf(c, sizeof c, "%d%%", (int)v->cal_pct);
            gfx_text(fb, 40, 19, c, 1);
        } else if (ui->cal_step == 2) gfx_text(fb, 0, R1, "DONE", 1);
        else lines64(fb, NULL, "FAILED:", "HEATER?", NULL);
        break;

    case SCR_CAL_POINT:
        if (ui->cal_step == 0 && ui->cal_preset_c) {
            const bool off = (v->state == SUP_OFF);
            mini_snprintf(b, sizeof b, "NOW %3d", ui_to_display_temp(s, v->temp_c));
            mini_snprintf(c, sizeof c, "SET %3d", ui_to_display_temp(s, off ? v->user_setpoint_c : v->setpoint_c));
            lines64(fb, ui->cal_solder == 1 ? "SOLDER PB" : "SOLDER LF", b, c, off ? "OK=HEAT" : (v->state == SUP_REG ? "OK=CAPTURE" : "WAIT"));
            break;
        }
        gfx_text(fb, 0, R0, "CAL: POINT", 1);
        if (ui->cal_step == 0) lines64(fb, NULL, "READY?", "OK = GO", NULL);
        else if (ui->cal_step == 1) {
            gfx_text(fb, 0, R1, "MEASURING", 1);
            gfx_hbar(fb, 0, 18, 36, 8, v->cal_pct * 10);
            mini_snprintf(c, sizeof c, "%d%%", (int)v->cal_pct);
            gfx_text(fb, 40, 19, c, 1);
        } else if (ui->cal_step == 2) {
            gfx_text(fb, 0, R1, "REFERENCE", 1);
            mini_snprintf(b, sizeof b, "%d" DEG "C", (int)ui->cal_ref_c);
            gfx_icon(fb, 0, R3, ICON_LEFT);
            gfx_text(fb, (gfx_width() - gfx_text_width(b, 1)) / 2, R3, b, 1);
            gfx_icon(fb, 59, R3, ICON_RIGHT);
        } else if (ui->cal_step == 3) gfx_text(fb, 0, R1, "SAVING...", 1);
        else if (ui->cal_step == 4) lines64(fb, NULL, "POINT", "REJECTED", NULL);
        else gfx_text(fb, 0, R1, "SAVED", 1);
        break;

    case SCR_FAULT: {
        const char *l1, *l2;
        const int f = ui->fault_idx;
        fault_lines64(f, &l1, &l2);
        if (((now / 250u) & 1u) == 0) {                      /* the icon and the code blink at 2 Hz */
            gfx_icon(fb, 0, 0, ICON_WARN);
            gfx_text(fb, 10, R0, fault_code((fault_id_t)f), 1);
        }
        lines64(fb, NULL, fault_title((fault_id_t)f), l1, l2);
        break;
    }

    case SCR_WARN:
        render64_warn(ui, fb);
        break;

    case SCR_INFO:
        render64_info(ui, fb);
        break;

    default:
        break;
    }

    if (ui->scr == SCR_FIRST_RUN) {                         /* S18 */
        gfx_clear(fb);
        gfx_text(fb, 0, R0, "TIP TYPE", 1);
        gfx_icon(fb, 0, 15, ICON_LEFT);
        const char *nm = ui->menu_val ? "MEASURED" : "WELLER RT";
        gfx_text(fb, (gfx_width() - gfx_text_width(nm, 1)) / 2, 14, nm, 1);
        gfx_icon(fb, 59, 15, ICON_RIGHT);
        gfx_text(fb, 0, 24, "OK=SELECT", 1);
    }
}
