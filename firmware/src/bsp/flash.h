#ifndef BSP_FLASH_H
#define BSP_FLASH_H
#include <stdint.h>
#include <stdbool.h>

/* Internal flash as a small non-volatile store (CH32X035: fast mode, 256-byte pages; a page is erased and programmed as a whole).
 * The last 4 KB of the 62 KB code flash are reserved for it (linker script: FLASH is 58 KB). The erased state is not 0xFF on every
 * WCH part, so the store never relies on it: a record is valid only with its magic, length and CRC. */
#define FLASH_PAGE_SIZE   256u
#define FLASH_STORE_BASE  0x0800E800u            /* 58 KB .. 62 KB */
#define FLASH_STORE_PAGES 16u

const uint8_t *flash_ptr(uint32_t addr);         /* memory-mapped read access inside the store area */
bool flash_erase_page(uint32_t addr);            /* page aligned; stalls the CPU (code runs from flash): only while the heater is idle */
bool flash_program_page(uint32_t addr, const uint8_t data[FLASH_PAGE_SIZE]);   /* the page must have been erased */
#endif
