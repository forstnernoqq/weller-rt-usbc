#include "flash.h"
#include "board.h"
#include "irq.h"
#include "ch32x035_flash.h"
#include <string.h>

/* Fast-mode page erase / page program through WCH's FLASH_ROM_ERASE / FLASH_ROM_WRITE (they unlock and lock themselves).
 * The CPU runs from flash, so it stalls during the operation; interrupts are blocked for its duration (as in WCH's example).
 * Pending interrupts run right afterwards. Erase/program times are not documented here: measure them at bring-up (`store`). */
static bool in_store(uint32_t addr)
{
    return !(addr & (FLASH_PAGE_SIZE - 1u)) && addr >= FLASH_STORE_BASE && addr < FLASH_STORE_BASE + FLASH_STORE_PAGES * FLASH_PAGE_SIZE;
}

const uint8_t *flash_ptr(uint32_t addr) { return (const uint8_t *)addr; }

bool flash_erase_page(uint32_t addr)
{
    if (!in_store(addr)) return false;
    const uint32_t m = irq_lock();
    const FLASH_Status s = FLASH_ROM_ERASE(addr, FLASH_PAGE_SIZE);
    irq_unlock(m);
    return s == FLASH_COMPLETE;
}

bool flash_program_page(uint32_t addr, const uint8_t data[FLASH_PAGE_SIZE])
{
    if (!in_store(addr)) return false;
    static uint32_t buf[FLASH_PAGE_SIZE / 4u];               /* word aligned copy */
    memcpy(buf, data, FLASH_PAGE_SIZE);
    const uint32_t m = irq_lock();
    const FLASH_Status s = FLASH_ROM_WRITE(addr, buf, FLASH_PAGE_SIZE);
    irq_unlock(m);
    return s == FLASH_COMPLETE && memcmp((const void *)addr, data, FLASH_PAGE_SIZE) == 0;
}
