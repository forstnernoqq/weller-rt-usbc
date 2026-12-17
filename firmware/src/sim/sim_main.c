/* Interactive host simulator: runs the complete firmware against the simulated world (charger, thermal plant,
 * OLED) and takes commands on stdin, so it can be driven by hand or from a script:
 *
 *   t <ms>                 run the simulation for <ms> milliseconds
 *   ok|up|down [long]      press OK, + or - (short ~70 ms, long ~900 ms); up/down follow the SWAP +/- setting
 *   cli <text>             send a console command (as typed on the UART)
 *   show                   print the OLED contents and the latest UART output
 *   status                 one line with state, temperatures and PD level
 *   tip on|off             connect / remove the tip
 *   sens <uV/K>            real sensitivity of the simulated tip sensor
 *   charger <mV>|5v        plug another charger (PD with fixed PDOs up to <mV>, or plain 5 V) and power-cycle the board
 *   r <ohm>                heater resistance
 *   quit
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_world.h"
#include "sim_hw.h"
#include "sim_core.h"
#include "../app/app.h"
#include "../app/cli.h"
#include "../app/supervisor.h"
#include "../app/ui/gfx.h"
#include "../bsp/clock.h"
#include "../bsp/gpio.h"
#include "../drv/heater.h"
#include "../drv/ssd1306.h"
#include "../svc/settings.h"

static void show(void)
{
    uint8_t fb[GFX_MAX_BYTES];
    static char dump[8192];
    sim_oled_get_region(fb, display_variants[ssd1306_variant()].col_start, (uint8_t)gfx_width(), (uint8_t)(gfx_height() / 8));
    gfx_dump(fb, dump, sizeof dump);
    printf("%s", dump);
    const char *u = sim_uart_tx_text();
    if (u && *u) printf("--- uart ---\n%s", u);
    sim_uart_tx_clear();
}

static void status(void)
{
    const sup_view_t *v = sup_view();
    printf("t=%lu ms state=%s indicated=%d C real=%.1f C set=%d duty=%d pm pd=%dV heater_pin=%s\n", (unsigned long)millis(),
           sup_state_str(v->state), (int)v->temp_c, sim_plant.T, (int)v->setpoint_c, (int)v->duty_pm, (int)v->pd_v,
           sim_heater_pin_timer() ? "ON" : "off");
}

static void press(const char *name, bool lng)
{
    uint8_t bits = 0;
    const bool swap = (settings_get()->flags & SET_FLAG_SWAP_UD) != 0;
    if (!strcmp(name, "ok")) bits = BTN_OK_BIT;
    else if (!strcmp(name, "up")) bits = swap ? BTN_DOWN_BIT : BTN_UP_BIT;
    else if (!strcmp(name, "down")) bits = swap ? BTN_UP_BIT : BTN_DOWN_BIT;
    if (bits) sim_world_press(bits, lng ? 900 : 70);
}

int main(void)
{
    sim_world_init();
    char line[256];
    printf("WRT firmware simulator (heater %s). Type 'quit' to leave.\n", HEATER_ENABLED ? "ENABLED" : "disabled: rebuild with -DHEATER_ENABLED=1 to heat");
    while (fgets(line, sizeof line, stdin)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char a[64] = "", b[64] = "";
        int n = sscanf(line, "%63s %63s", a, b);
        if (n < 1) continue;
        if (!strcmp(a, "quit")) break;
        else if (!strcmp(a, "t") && n >= 2) sim_world_step_ms((uint32_t)atoi(b));
        else if (!strcmp(a, "ok") || !strcmp(a, "up") || !strcmp(a, "down")) press(a, n >= 2 && !strcmp(b, "long"));
        else if (!strcmp(a, "cli")) cli_exec(line + 4, millis());
        else if (!strcmp(a, "show")) show();
        else if (!strcmp(a, "status")) status();
        else if (!strcmp(a, "tip")) sim_plant.tip_present = (n >= 2 && !strcmp(b, "on"));
        else if (!strcmp(a, "sens") && n >= 2) sim_plant.uv_per_k = atof(b);
        else if (!strcmp(a, "charger") && n >= 2) { if (!strcmp(b, "5v")) sim_pd_plug_plain5v(); else sim_world_plug((uint32_t)atoi(b)); sim_world_boot(); }
        else if (!strcmp(a, "r") && n >= 2) sim_plant.heater_r_ohm = atof(b);
        else printf("?\n");
    }
    return 0;
}
