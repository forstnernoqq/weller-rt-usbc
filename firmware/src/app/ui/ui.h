#ifndef UI_H
#define UI_H
#include <stdint.h>
#include <stdbool.h>
#include "gfx.h"
#include "../supervisor.h"
#include "../control.h"
#include "../power_mgr.h"
#include "../../drv/buttons.h"
#include "../../svc/settings.h"
#include "../../svc/calib.h"

/* Screens and navigation (§7). Pure logic: renders into a framebuffer, sends commands to the supervisor. */
typedef enum {
    SCR_SPLASH = 0, SCR_PD_WAIT, SCR_PD_DEGRADED, SCR_MAIN, SCR_SET_EDIT, SCR_MENU, SCR_MENU_EDIT, SCR_CAL_MENU,
    SCR_CAL_ZERO, SCR_CAL_POINT, SCR_FAULT, SCR_WARN, SCR_INFO, SCR_FIRST_RUN, SCR_CONFIRM, SCR_UPDATE
} ui_screen_t;

typedef struct {
    const sup_view_t *view;
    const meas_t *meas;
    const power_status_t *pd;
    const settings_t *settings;
    const cal_t *cal;
    bool     display_ok;
    bool     eeprom_warning;       /* W01: defaults were loaded */
    uint8_t  refused;              /* REFUSE_* of the last rejected command (already taken from the supervisor) */
    const char *reset_cause;
    uint32_t serial32;
    uint16_t boots;
    uint32_t heater_minutes;
    bool     measured_tip_available;
} ui_inputs_t;

typedef struct ui_s {
    ui_screen_t scr;
    uint32_t scr_since, last_input, last_activity_cmd;
    int16_t  edit_val;             /* set-point edit (whole C) or generic edit value */
    int32_t  menu_val;
    uint8_t  menu_top, menu_row, menu_idx;
    uint8_t  edit_id;
    uint8_t  info_page;
    uint8_t  cal_step;
    int16_t  cal_ref_c;
    int16_t  cal_preset_c;         /* solder-reference calibration: preset reference temperature (0: plain point calibration) */
    uint8_t  cal_solder;           /* 1 leaded, 2 lead-free (title) */
    uint8_t  warn_kind;
    uint32_t warn_until;
    bool     degraded_shown, eeprom_warn_shown, first_run_done;
    uint8_t  confirm_id;
    ui_screen_t return_scr;
    uint8_t  fault_idx;
    const ui_inputs_t *in;
} ui_t;

void ui_init(ui_t *ui);
void ui_event(ui_t *ui, const btn_event_t *e, uint32_t now_ms);
void ui_tick(ui_t *ui, uint32_t now_ms, const ui_inputs_t *in);
void ui_render(const ui_t *ui, uint8_t *fb, uint32_t now_ms);

/* helpers shared with the tests */
int  ui_menu_count(void);
uint8_t ui_menu_id_update(void);                          /* menu id of FW UPDATE (tests) */
const char *ui_menu_name(int idx);
int  ui_to_display_temp(const settings_t *s, int c);   /* C -> C or F */
extern const char UI_DEG[];                                /* "°" */

enum { WARN_NONE = 0, WARN_EEPROM, WARN_REFUSE_FAULT, WARN_REFUSE_PD, WARN_REFUSE_CAL, WARN_REFUSE_SENSOR,
       WARN_REFUSE_DISPLAY, WARN_REFUSE_NOT_OFF, WARN_REFUSE_NOT_STABLE, WARN_SAVED, WARN_CAL_FAIL };
#endif
