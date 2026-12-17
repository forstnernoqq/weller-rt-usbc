#ifndef DISPLAY_VARIANTS_H
#define DISPLAY_VARIANTS_H
#include <stdint.h>

/* Everything that can differ between generic SSD1306-class OLED panels (§3.1a): geometry, mapping and drive settings. */
typedef struct {
    uint8_t addr7;        /* 0x3C or 0x3D (the probe tries both) */
    uint8_t seg_remap;    /* 0xA0 or 0xA1 */
    uint8_t com_remap;    /* 0xC0 or 0xC8 */
    uint8_t com_pins;     /* 0x02 or 0x12 */
    uint8_t col_start;    /* first column address of the visible window (0, 28, 32, ...) */
    uint8_t contrast;     /* default for MED */
    uint8_t precharge;    /* 0x22 or 0xF1 */
    uint8_t vcomh;        /* 0x40 or 0x20 */
    uint8_t width;        /* visible columns */
    uint8_t pages;        /* visible rows / 8 */
    uint8_t mux;          /* multiplex ratio - 1 (0x0F = 16 rows, 0x1F = 32, 0x27 = 40) */
    uint8_t disp_off;     /* display offset (D3) */
} display_variant_t;

#define DISPLAY_VARIANT_COUNT 6
#define DISPLAY_VARIANT_CUSTOM 5     /* RAM copy edited from the console ("oled geom"), owned by the driver */
extern const display_variant_t display_variants[DISPLAY_VARIANT_COUNT];
const char *display_variant_name(uint8_t idx);
#endif
