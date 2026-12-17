#ifndef SIM_WORLD_H
#define SIM_WORLD_H
#include <stdint.h>
#include <stdbool.h>

/* A complete simulated world around the firmware: USB PD charger (sim_pd in sim_hw.h), heater supply (Q3, VH bank), thermal plant
 * with a thermocouple tip, cold-junction NTC, OLED panel (fake I2C device), buttons. Used by the end-to-end test and the
 * interactive simulator. */
typedef struct {
    /* tip thermal model: C dT/dt = P - k (T - Ta) */
    double T, C, k, Ta;
    double uv_per_k;            /* tip sensor sensitivity in uV/K */
    bool   tip_present;         /* false: the input bias pulls the amplifier to the rail */
    double vdd_mv;              /* 3V3 rail = ADC reference */
    double noise_uv;            /* amplitude of the uniform noise on the thermocouple EMF, input referred */
    double mcu_temp_c;          /* board temperature at the jack (the NTC and the cold junction) */
    bool   ntc_open;
    /* heater supply */
    double charger_current_a;   /* the source folds back when the average load exceeds it */
    double heater_r_ohm;
    bool   q2_shorted;          /* fault injection: the heater FET conducts all the time */
    double vh_mv;
    /* bookkeeping */
    double heater_energy_j;
    double max_T;
    int    pg_drops;            /* fold-back events */
    bool   collapsed;
} sim_plant_t;

extern sim_plant_t sim_plant;

void sim_world_init(void);                 /* resets the world (a 5/9/12/15/20 V PD charger attached) and starts the firmware (app_init) */
void sim_world_boot(void);                 /* power cycle: the firmware starts again, the flash and the plant stay */
void sim_world_step_ms(uint32_t ms);
void sim_world_press(uint8_t btn_bits, uint32_t hold_ms);     /* BTN_*_BIT mask */
void sim_world_plug(uint32_t max_mv);     /* a PD charger with fixed PDOs 5 V .. max_mv (3 A each) */
uint32_t sim_requested_mv(void);           /* VBUS of the charger */
#endif
