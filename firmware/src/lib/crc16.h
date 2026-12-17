#ifndef CRC16_H
#define CRC16_H
#include <stdint.h>
#include <stddef.h>
/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final xor. */
uint16_t crc16_ccitt(const void *data, size_t len);
/* CRC-32 (IEEE 802.3, reflected) used to derive the 8-digit serial shown to the user. */
uint32_t crc32_ieee(const void *data, size_t len);
#endif
