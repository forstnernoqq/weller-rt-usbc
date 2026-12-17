#ifndef SIM_HW_H
#define SIM_HW_H
#include <stdint.h>
#include <stdbool.h>
#include "../bsp/adc.h"
#include "../bsp/i2c_bus.h"
#include "../drv/pd_sink.h"

/* ---- GPIO / buttons ------------------------------------------------------------------------ */
void sim_set_buttons(uint8_t raw);
bool sim_heater_pin_timer(void);        /* PB9 currently owned by the timer */
uint16_t sim_heater_carrier_pm(void);   /* carrier duty for the current frame */
bool sim_q3(void);
bool sim_led(void);
int  sim_oled_reset_pulses(void);
void sim_gpio_reset(void);

/* ---- timer ---------------------------------------------------------------------------------- */
void sim_frame_set_phase_us(int64_t phase_us);    /* -1 = follow the sim clock */
void sim_frame_latch(void);                       /* frame start: the preloaded carrier duty becomes active */
uint16_t sim_frame_active_carrier_pm(void);

/* ---- ADC -------------------------------------------------------------------------------------- */
void sim_adc_inject(const adc_burst_t *b);        /* calls control_on_burst() */
bool sim_adc_started(void);
void sim_adc_clear_started(void);

/* ---- I2C with a fake OLED --------------------------------------------------------------------- */
void sim_i2c_reset(void);
bool sim_i2c_pump(void);                           /* complete one job; false if the queue is empty */
void sim_i2c_pump_all(void);
void sim_i2c_fail_next(int n, i2c_status_t st);    /* the next n jobs fail with st */
void sim_i2c_set_fail_all(bool on, i2c_status_t st);
extern int sim_i2c_recover_calls;

void sim_oled_set_addr(uint8_t addr7);             /* which address the panel answers on (0 = none) */
void sim_oled_get_region(uint8_t *out, uint8_t col_start, uint8_t width, uint8_t pages);   /* any geometry, page-major */
void sim_oled_reset(void);
extern uint8_t sim_oled_cmds[512];                 /* every command byte received, in order */
extern int sim_oled_cmd_n;
extern int sim_oled_data_frames;
bool sim_oled_display_on(void);
bool sim_oled_charge_pump(void);
bool sim_oled_ever_data_before_on(void);

/* ---- internal flash (store pages) -------------------------------------------------------------- */
#define SIM_FLASH_ERASED 0xE339u                   /* what WCH flash reads after an erase (not 0xFF): the store must not care */
void sim_flash_reset(void);                        /* erase the simulated store pages (a power cycle keeps them) */
uint8_t *sim_flash_data(void);
void sim_flash_cut_after(int ops, bool torn);      /* power is lost during the (ops+1)-th erase/program from now */
void sim_flash_power_back(void);
extern int sim_flash_erases, sim_flash_programs, sim_flash_violations;

/* ---- UART -------------------------------------------------------------------------------------- */
void sim_uart_rx_str(const char *s);
const char *sim_uart_tx_text(void);
void sim_uart_tx_clear(void);

/* ---- sys ----------------------------------------------------------------------------------------- */
extern bool sim_sys_reset_called;
extern int sim_bootloader_calls;
extern int sim_wdg_feeds;
void sim_sys_reset(void);

/* ---- fake USB PD source on the CC line -------------------------------------------------------------- */
typedef struct {
    bool     attached;
    bool     pd_capable;           /* false: a plain 5 V Type-C source (never sends capabilities) */
    uint8_t  cc;                   /* 1 or 2 */
    uint8_t  n_pdo;
    pd_pdo_t pdo[PD_MAX_PDO];
    uint8_t  rev;                  /* 1 = PD 2.0, 2 = PD 3.0 */
    uint32_t ps_rdy_delay_ms;      /* Accept -> PS_RDY */
    bool     reject_all;           /* answer every Request with Reject */
    uint16_t vbus_mv;              /* current output voltage */
    uint32_t requests, soft_resets_rx, rejects_tx, caps_tx, bad_requests;
    uint32_t last_rdo;
} sim_pd_source_t;
extern sim_pd_source_t sim_pd;
void sim_pd_reset(void);                           /* detached, nothing queued */
void sim_pd_plug(const uint16_t *mv, const uint16_t *ma, uint8_t n);   /* attach a PD source with these fixed PDOs */
void sim_pd_plug_plain5v(void);                    /* attach a source without PD */
void sim_pd_step_ms(uint32_t now_ms);              /* deliver due messages, voltage transitions */
void sim_pd_send_soft_reset(void);                 /* the source resets the protocol */
void sim_pd_send_caps(void);                       /* the source re-sends its capabilities */
#endif
