#include "gfx.h"
#include <string.h>

static int g_w = GFX_W, g_h = GFX_H;

void gfx_set_size(int w, int h)
{
    if (w <= 0 || h <= 0 || (h & 7) || w * h / 8 > GFX_MAX_BYTES) return;
    g_w = w; g_h = h;
}
int gfx_width(void) { return g_w; }
int gfx_height(void) { return g_h; }
int gfx_bytes(void) { return g_w * g_h / 8; }

void gfx_clear(uint8_t *fb) { memset(fb, 0, (size_t)gfx_bytes()); }

void gfx_pixel(uint8_t *fb, int x, int y, int on)
{
    if (x < 0 || y < 0 || x >= g_w || y >= g_h) return;
    uint8_t *p = &fb[(y >> 3) * g_w + x];
    if (on) *p = (uint8_t)(*p | (1u << (y & 7)));
    else *p = (uint8_t)(*p & ~(1u << (y & 7)));
}

void gfx_rect(uint8_t *fb, int x, int y, int w, int h)
{
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) gfx_pixel(fb, xx, yy, 1);
}

void gfx_frame(uint8_t *fb, int x, int y, int w, int h)
{
    for (int xx = x; xx < x + w; xx++) { gfx_pixel(fb, xx, y, 1); gfx_pixel(fb, xx, y + h - 1, 1); }
    for (int yy = y; yy < y + h; yy++) { gfx_pixel(fb, x, yy, 1); gfx_pixel(fb, x + w - 1, yy, 1); }
}

static void glyph(uint8_t *fb, const uint8_t *cols, int x, int y, int scale)
{
    for (int cx = 0; cx < 5; cx++)
        for (int ry = 0; ry < 7; ry++)
            if (cols[cx] & (1u << ry))
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++)
                        gfx_pixel(fb, x + cx * scale + sx, y + ry * scale + sy, 1);
}

int gfx_text(uint8_t *fb, int x, int y, const char *s, int scale)
{
    for (; *s; s++) {
        const uint8_t *g;
        if ((uint8_t)s[0] == 0xC2 && (uint8_t)s[1] == 0xB0) { g = FONT_DEG; s++; }
        else g = font_glyph(*s);
        glyph(fb, g, x, y, scale);
        x += 6 * scale;
    }
    return x;
}

int gfx_text_width(const char *s, int scale)
{
    int n = 0;
    for (; *s; s++) { if ((uint8_t)s[0] == 0xC2 && (uint8_t)s[1] == 0xB0) s++; n++; }
    return n * 6 * scale;
}

void gfx_text_centered(uint8_t *fb, int y, const char *s, int scale)
{
    gfx_text(fb, (g_w - gfx_text_width(s, scale)) / 2, y, s, scale);
}

void gfx_icon(uint8_t *fb, int x, int y, int icon)
{
    if (icon < 0 || icon >= ICON_COUNT) return;
    const icon_t *ic = &ICONS[icon];
    for (int ry = 0; ry < ic->h; ry++)
        for (int rx = 0; rx < ic->w; rx++)
            if (ic->rows[ry] & (1u << rx)) gfx_pixel(fb, x + rx, y + ry, 1);
}

static int clamp_pm(int f) { return f < 0 ? 0 : (f > 1000 ? 1000 : f); }

void gfx_hbar(uint8_t *fb, int x, int y, int w, int h, int frac_pm)
{
    gfx_frame(fb, x, y, w, h);
    const int inner = w - 4;
    const int n = (inner * clamp_pm(frac_pm) + 500) / 1000;
    gfx_rect(fb, x + 2, y + 2, n, h - 4);
}

void gfx_vbar(uint8_t *fb, int x, int y, int w, int h, int frac_pm)
{
    gfx_frame(fb, x, y, w, h);
    const int inner = h - 2;
    const int n = (inner * clamp_pm(frac_pm) + 500) / 1000;
    gfx_rect(fb, x + 1, y + h - 1 - n, w - 2, n);
}

int gfx_dump(const uint8_t *fb, char *out, int max)
{
    int pos = 0;
    static const char *const BLK[4] = { " ", "\xE2\x96\x80", "\xE2\x96\x84", "\xE2\x96\x88" };   /* space, upper, lower, full */
    for (int y = 0; y < g_h; y += 2) {
        for (int x = 0; x < g_w; x++) {
            int t = (fb[(y >> 3) * g_w + x] >> (y & 7)) & 1;
            int b = (fb[((y + 1) >> 3) * g_w + x] >> ((y + 1) & 7)) & 1;
            const char *s = BLK[(t && b) ? 3 : (t ? 1 : (b ? 2 : 0))];
            size_t l = strlen(s);
            if (pos + (int)l + 2 >= max) return pos;
            memcpy(out + pos, s, l);
            pos += (int)l;
        }
        out[pos++] = '\n';
    }
    out[pos] = 0;
    return pos;
}
