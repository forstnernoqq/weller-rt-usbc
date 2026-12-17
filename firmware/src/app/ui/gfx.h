#ifndef GFX_HEADER_H
#define GFX_HEADER_H
#include <stdint.h>
#include "font_data.h"

/* Monochrome framebuffer, page-major: byte = 8 vertical pixels, bit 0 on top (SSD1306 GDDRAM). The size follows the panel
 * (gfx_set_size): 96x16 by default, 64x32 on the assembled 0.49" panel. Buffers are sized GFX_MAX_BYTES. */
#define GFX_W 96                       /* default panel */
#define GFX_H 16
#define GFX_BYTES (GFX_W * GFX_H / 8)
#define GFX_MAX_BYTES 384

void gfx_set_size(int w, int h);       /* h a multiple of 8; w*h/8 <= GFX_MAX_BYTES */
int  gfx_width(void);
int  gfx_height(void);
int  gfx_bytes(void);

void gfx_clear(uint8_t *fb);
void gfx_pixel(uint8_t *fb, int x, int y, int on);
void gfx_rect(uint8_t *fb, int x, int y, int w, int h);            /* filled */
void gfx_frame(uint8_t *fb, int x, int y, int w, int h);           /* 1 px outline */
/* Text: 5x7 glyphs on a 6 px advance, `scale` 1 or 2 (big digits). "°" (UTF-8 C2 B0) is the degree sign.
 * Returns the x position after the last glyph. */
int gfx_text(uint8_t *fb, int x, int y, const char *s, int scale);
int gfx_text_width(const char *s, int scale);
void gfx_text_centered(uint8_t *fb, int y, const char *s, int scale);
void gfx_icon(uint8_t *fb, int x, int y, int icon);
void gfx_hbar(uint8_t *fb, int x, int y, int w, int h, int frac_pm);   /* frame + fill from the left */
void gfx_vbar(uint8_t *fb, int x, int y, int w, int h, int frac_pm);   /* frame + fill from the bottom */

/* Test helper: the framebuffer as text, two pixel rows per line (the format used in the spec mock-ups). */
int gfx_dump(const uint8_t *fb, char *out, int max);
#endif
