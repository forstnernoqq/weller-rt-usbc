#ifndef BSP_I2C_BUS_H
#define BSP_I2C_BUS_H
#include <stdint.h>
#include <stdbool.h>

/* I2C master with a small job queue (§3.5). v2: software I2C on PB3 (SDA) / PB4 (SCL), clocked from the main loop by i2c_poll()
 * (the I2C peripheral of the QFN28 only exists on PC16..19 and does not work on some lots, v2 §2.2). Jobs and their buffers must
 * stay valid until `done` has been called; `done` runs in the main loop. Addresses are 7-bit (0x3C, not 0x78). A job writes `wr` (may be empty) and then,
 * after a repeated start, reads `rd` (may be empty). Each transfer is limited to 255 bytes. */
typedef enum { I2C_OK = 0, I2C_NACK, I2C_BUSERR, I2C_ARLO, I2C_TIMEOUT, I2C_ABORTED } i2c_status_t;

typedef struct i2c_job {
    uint8_t addr7;
    const uint8_t *wr;
    uint16_t wr_len;
    uint8_t *rd;
    uint16_t rd_len;
    void (*done)(struct i2c_job *job, i2c_status_t st);
    void *ctx;
    /* driver-owned */
    volatile i2c_status_t status;
    volatile uint8_t state;
    struct i2c_job *next;
} i2c_job_t;

typedef struct {
    uint32_t jobs_ok, jobs_err, nack, buserr, arlo, timeouts, recoveries;
} i2c_stats_t;

void i2c_init(uint32_t hz);                 /* 100000 or 400000 */
void i2c_set_speed(uint32_t hz);
uint32_t i2c_speed(void);
bool i2c_submit(i2c_job_t *job);            /* false if the queue is full or the job is already queued */
bool i2c_idle(void);
bool i2c_wait_idle(uint32_t timeout_ms);    /* boot-time helper: spins until the queue is empty */
void i2c_tick_1ms(void);                    /* timeouts (called from SysTick) */
void i2c_poll(void);                        /* main loop, every millisecond: clocks the bits (bounded time slice) */
void i2c_recover(void);                     /* abort everything, clock the bus free, restart the peripheral */
uint32_t i2c_est_duration_us(uint16_t bytes);
const i2c_stats_t *i2c_stats(void);

/* raw bus state for bring-up diagnostics (console "i2c lines") */
typedef struct { bool scl, sda; uint32_t isr, cr1, cr2, timingr; } i2c_debug_t;
void i2c_debug_read(i2c_debug_t *d);
#endif
