#ifndef FLASH_STORE_H
#define FLASH_STORE_H
#include <stdint.h>
#include <stdbool.h>
#include "../svc/settings.h"

/* Settings, calibration and counters in the MCU flash (the board has no EEPROM). It keeps the 256-byte image of the settings
 * engine (store_ops_t). CH32X035 flash is erased and programmed in whole 256-byte pages, so a record takes two pages:
 *   page A: magic, sequence, length, crc16, image[0..239]
 *   page B: image[240..255], sequence, crc16, ..., COMMIT, ~COMMIT     (programmed last; the commit pair ends the page)
 * 16 pages = 8 record slots used round robin; the newest valid record wins. Power loss at any step leaves the previous record. */
#define FSTORE_IMAGE      256u
#define FSTORE_SLOTS      8u

typedef struct {
    uint32_t seq;                       /* sequence number of the newest committed record (0: none) */
    uint8_t  slot;                      /* slot of that record */
    uint8_t  step;                      /* write state machine (0 = idle) */
    uint32_t commits, erases, errors;
    bool     dirty, last_ok, blank;
} fstore_stats_t;

void flash_store_init(void);            /* scan the slots and load the newest record into the RAM image */
const store_ops_t *flash_store_ops(void);
/* Call every millisecond. Writes the image ~300 ms after the last change, one page operation per call and only while
 * may_stall is true (each erase/program stalls the CPU for a few ms). */
void flash_store_task(uint32_t now_ms, bool may_stall);
const fstore_stats_t *flash_store_stats(void);
#endif
