#include "display_variants.h"

/* Columns: addr, seg, com, com_pins, col_start, contrast, precharge, vcomh, width, pages, mux, disp_off */
const display_variant_t display_variants[DISPLAY_VARIANT_COUNT] = {
    /* 0 A: reference panel (DM-OLED069-642) 96x16: SEG127..SEG32, columns 0..95 with A1h */
    { 0x3C, 0xA1, 0xC8, 0x02, 0,  0x8F, 0x22, 0x40, 96, 2, 0x0F, 0x00 },
    /* 1 B: 96x16 with the visible columns at column addresses 32..127 (no segment remap needed) */
    { 0x3C, 0xA0, 0xC8, 0x02, 32, 0x8F, 0x22, 0x40, 96, 2, 0x0F, 0x00 },
    /* 2 C: 96x16, alternative COM wiring */
    { 0x3C, 0xA1, 0xC8, 0x12, 0,  0x8F, 0x22, 0x40, 96, 2, 0x0F, 0x00 },
    /* 3 D: 0.49" 64x32 (SSD1306/SSD1315 typical): SEG32..SEG95, alternative COM wiring, 32 rows */
    { 0x3C, 0xA1, 0xC8, 0x12, 32, 0x8F, 0xF1, 0x30, 64, 4, 0x1F, 0x00 },
    /* 4 E: 0.42" 72x40 (SSD1306/SSD1315 typical): SEG28..SEG99, alternative COM wiring, 40 rows */
    { 0x3C, 0xA1, 0xC8, 0x12, 28, 0x8F, 0xF1, 0x30, 72, 5, 0x27, 0x00 },
    /* 5: custom, replaced at run time by the driver (this entry is only the initial value) */
    { 0x3C, 0xA1, 0xC8, 0x12, 32, 0x8F, 0xF1, 0x30, 64, 4, 0x1F, 0x00 },
};

const char *display_variant_name(uint8_t idx)
{
    switch (idx) {
    case 0: return "A 96x16 reference";
    case 1: return "B 96x16 col offset 32";
    case 2: return "C 96x16 alt COM";
    case 3: return "D 64x32 (0.49in)";
    case 4: return "E 72x40 (0.42in)";
    case 5: return "custom (oled geom)";
    default: return "?";
    }
}
