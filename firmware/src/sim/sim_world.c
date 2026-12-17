#include "sim_world.h"
#include "sim_core.h"
#include "sim_hw.h"
#include "../app/app.h"
#include "../app/control.h"
#include "../bsp/adc.h"
#include "../bsp/clock.h"
#include "../bsp/gpio.h"
#include "../bsp/tim_frame.h"
#include "../config.h"
#include "../drv/heater.h"
#include "../lib/carrier.h"
#include <math.h>
#include <string.h>

sim_plant_t sim_plant;

static uint32_t g_frame_idx;
static bool g_meas_done;
static uint32_t g_collapse_until;
static uint16_t g_vbus_nominal;
static uint32_t g_rng = 12345u;

static double frand(void)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return ((double)(g_rng >> 8) / (double)(1u << 24)) * 2.0 - 1.0;
}

uint32_t sim_requested_mv(void) { return sim_pd.vbus_mv; }

void sim_world_plug(uint32_t max_mv)
{
    static const uint16_t V[] = { 5000, 9000, 12000, 15000, 20000 };
    uint16_t mv[5], ma[5];
    uint8_t n = 0;
    for (int i = 0; i < 5; i++) if (V[i] <= max_mv || i == 0) { mv[n] = V[i]; ma[n] = 3000; n++; }
    sim_pd_plug(mv, ma, n);
    g_collapse_until = 0;
    sim_plant.collapsed = false;
}

void sim_world_boot(void)
{
    const uint8_t held = gpio_buttons_raw();                      /* buttons held through the power cycle stay held */
    sim_gpio_reset();
    sim_set_buttons(held);
    sim_i2c_reset();
    sim_uart_tx_clear();
    sim_sys_reset();
    g_frame_idx = 0; g_meas_done = false;
    const sim_pd_source_t keep = sim_pd;                          /* the charger stays plugged in; it starts over at 5 V */
    sim_pd_reset();
    if (keep.attached) {
        uint16_t mv[PD_MAX_PDO], ma[PD_MAX_PDO];
        for (uint8_t i = 0; i < keep.n_pdo; i++) { mv[i] = keep.pdo[i].mv; ma[i] = keep.pdo[i].ma; }
        if (keep.pd_capable) sim_pd_plug(mv, ma, keep.n_pdo); else sim_pd_plug_plain5v();
    }
    sim_plant.vh_mv = 0;
    app_init();
}

void sim_world_init(void)
{
    sim_time_set_us(1000000);
    memset(&sim_plant, 0, sizeof sim_plant);
    sim_plant.T = 25.0; sim_plant.C = 0.5; sim_plant.k = 0.03; sim_plant.Ta = 25.0;
    sim_plant.uv_per_k = 10.0; sim_plant.tip_present = true; sim_plant.vdd_mv = VDD_NOMINAL_MV; sim_plant.noise_uv = 1.0;
    sim_plant.mcu_temp_c = 25.0;
    sim_plant.charger_current_a = 3.0; sim_plant.heater_r_ohm = 3.6;
    sim_pd_reset();
    sim_world_plug(20000);
    sim_flash_reset();                                            /* a new board: the settings store is blank */
    sim_set_buttons(0);
    sim_world_boot();
}

static uint16_t adc12(double mv)
{
    double v = mv / sim_plant.vdd_mv * 4095.0;
    if (v < 0) v = 0;
    if (v > 4095) v = 4095;
    return (uint16_t)(v + 0.5);
}

static adc_burst_t make_burst(void)
{
    adc_burst_t b;
    memset(&b, 0, sizeof b);
    const double cj = sim_plant.mcu_temp_c;                       /* the cold junction is the jack, where the NTC sits */
    const double emf_uv = sim_plant.uv_per_k * (sim_plant.T - cj);
    const double gain = AMP_GAIN_MILLI / 1000.0;
    for (int i = 0; i < ADC_BURST_N; i++) {
        double pin_uv = sim_plant.tip_present ? (emf_uv + sim_plant.noise_uv * frand()) * gain : 1e7;    /* open input: rail */
        b.v[i] = adc12(pin_uv / 1000.0);
    }
    const double k = (double)SENSE_RBOT_OHM / (SENSE_RTOP_OHM + SENSE_RBOT_OHM);
    b.vh = adc12(sim_plant.vh_mv * k);
    b.out = adc12((sim_plant.q2_shorted && sim_q3()) ? sim_plant.vh_mv * k : 0.0);        /* in the hole Q2 is off */
    const double t = sim_plant.mcu_temp_c + 273.15;
    const double r = NTC_R25_OHM * exp((double)NTC_B * (1.0 / t - 1.0 / 298.15));
    b.ntc = sim_plant.ntc_open ? 4095 : adc12(sim_plant.vdd_mv * r / (r + NTC_RREF_OHM));
    b.vref = adc12(VREFINT_NOM_MV);
    return b;
}

static void supply_step(uint32_t now_ms, bool overloaded)
{
    if (sim_pd.vbus_mv > 5000 && !sim_plant.collapsed) g_vbus_nominal = sim_pd.vbus_mv;
    if (overloaded && !sim_plant.collapsed) {                     /* the charger folds back (constant current, then hiccup) */
        sim_plant.collapsed = true;
        sim_plant.pg_drops++;
        g_vbus_nominal = sim_pd.vbus_mv;
        sim_pd.vbus_mv = (uint16_t)(sim_pd.vbus_mv / 2u);
    }
    if (overloaded) g_collapse_until = now_ms + 300u;
    if (sim_plant.collapsed && (int32_t)(now_ms - g_collapse_until) >= 0) {
        sim_plant.collapsed = false;
        sim_pd.vbus_mv = g_vbus_nominal;
    }
    /* VH: Q3 ramps the bank in ~7 ms (soft start), it discharges through the dividers when Q3 is off (tens of seconds) */
    const double vbus = sim_pd.attached ? sim_pd.vbus_mv : 0.0;
    if (sim_q3()) {
        const double step = 2000.0;                               /* mV per ms */
        if (sim_plant.vh_mv < vbus) sim_plant.vh_mv = fmin(vbus, sim_plant.vh_mv + step);
        else sim_plant.vh_mv = vbus;
    } else {
        sim_plant.vh_mv *= exp(-0.001 / 25.0);
    }
}

void sim_world_step_ms(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        sim_time_advance_us(1000);
        const uint64_t t = sim_time_us();
        const uint32_t now_ms = (uint32_t)(t / 1000u);
        app_systick_1ms();
        sim_pd_step_ms(now_ms);

        /* TIM3 frame emulation */
        const heater_timing_t *ht = heater_timing();
        const uint32_t idx = (uint32_t)(t / ht->frame_us);
        const uint32_t phase = (uint32_t)(t % ht->frame_us);
        if (idx != g_frame_idx) { g_frame_idx = idx; g_meas_done = false; sim_frame_latch(); frame_on_update(); }
        if (!g_meas_done && phase >= ht->t_meas_us) {
            g_meas_done = true;
            frame_on_meas_point();
            if (sim_adc_started()) {
                sim_adc_clear_started();
                adc_burst_t b = make_burst();
                sim_adc_inject(&b);
            }
        }

        /* heater, supply and thermal plant (1 ms integration; the carrier is averaged) */
        const bool window = phase < ht->t_hole_us;
        double frac = (sim_heater_pin_timer() && window) ? sim_frame_active_carrier_pm() / 1000.0 : 0.0;
        frac *= carrier_ramp_q15(phase, ht->t_hole_us, CARRIER_RAMP_US) / (double)CARRIER_Q15_ONE;
        if (sim_plant.q2_shorted) frac = 1.0;
        if (!sim_q3() && sim_plant.vh_mv < 1000.0) frac = 0.0;
        const double v = sim_plant.vh_mv / 1000.0;
        const double p_heater = frac * v * v / sim_plant.heater_r_ohm;
        const bool overloaded = frac * v / sim_plant.heater_r_ohm > sim_plant.charger_current_a && sim_plant.charger_current_a > 0;
        supply_step(now_ms, overloaded);
        sim_plant.T += (p_heater - sim_plant.k * (sim_plant.T - sim_plant.Ta)) / sim_plant.C * 0.001;
        sim_plant.heater_energy_j += p_heater * 0.001;
        if (sim_plant.T > sim_plant.max_T) sim_plant.max_T = sim_plant.T;

        app_run();
        sim_i2c_pump_all();
    }
}

void sim_world_press(uint8_t bits, uint32_t hold_ms)
{
    sim_set_buttons(bits);
    sim_world_step_ms(hold_ms);
    sim_set_buttons(0);
    sim_world_step_ms(60);
}
