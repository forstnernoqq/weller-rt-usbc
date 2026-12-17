#ifndef SSD1306_H
#define SSD1306_H
#include <stdint.h>
#include <stdbool.h>
#include "display_variants.h"

/* Non-blocking SSD1306 (96x16) driver on the I2C job queue (§3). Everything is a queued job with a
 * timeout; errors lead to a retry, a bus recovery plus full re-init, and finally DISPLAY_FAILED. */
#define OLED_W 96                               /* geometry the current UI renders (96x16) */
#define OLED_H 16
#define OLED_FB_BYTES (OLED_W * OLED_H / 8)     /* 192, page-major, bit 0 = top pixel of a page */
#define OLED_FB_MAX 384                         /* largest supported panel: 72x40 = 360 bytes (128x24 and 96x32 fit as well) */

typedef enum {
    OLED_UNINIT = 0, OLED_PROBE, OLED_PRE_WAIT, OLED_INIT, OLED_CLEAR, OLED_VCC_WAIT, OLED_ON,
    OLED_RUN, OLED_FAILED
} oled_state_t;

typedef struct {
    uint32_t pushes, soft_refreshes, errors, recoveries, reinits;
    uint8_t  fail_count;
} oled_stats_t;

/* Command stream builder (pure, used by the driver and the tests). Returns the number of bytes. */
uint16_t ssd1306_build_init(const display_variant_t *v, uint8_t contrast, uint8_t *out, uint16_t max);
uint16_t ssd1306_build_soft_refresh(const display_variant_t *v, uint8_t contrast, uint8_t *out, uint16_t max);
uint16_t ssd1306_build_window(const display_variant_t *v, uint8_t *out, uint16_t max);
uint8_t  ssd1306_contrast_for_level(uint8_t level);      /* 0 LOW 0x3F, 1 MED 0x8F, 2 HIGH 0xCF */

void ssd1306_start(uint8_t variant_idx, uint8_t contrast_level, uint32_t now_ms);
void ssd1306_task(uint32_t now_ms);
void ssd1306_submit_frame(const uint8_t *fb);                  /* copies width*pages bytes (see ssd1306_fb_bytes); pushed when due */
void ssd1306_set_custom(const display_variant_t *v);          /* edit variant 5 and select it (re-init) */
uint8_t  ssd1306_width(void);
uint8_t  ssd1306_pages(void);
uint16_t ssd1306_fb_bytes(void);
void ssd1306_set_contrast_level(uint8_t level);
void ssd1306_sleep(bool sleep);
bool ssd1306_send_raw(const uint8_t *cmds, uint8_t n);        /* one command burst (<= 24 bytes); false if busy */
void ssd1306_set_variant(uint8_t idx);                        /* forces a re-init */
void ssd1306_set_flip(bool flip);                             /* rotate 180 degrees (segment and COM remap, column window) */
void ssd1306_set_addr_override(uint8_t addr7);                /* 0 = auto probe */
void ssd1306_reinit(void);
void ssd1306_suspend_soft_refresh(uint32_t until_ms);         /* for the A5 (all pixels on) test */

oled_state_t ssd1306_state(void);
bool ssd1306_ready(void);                  /* RUN and no recent errors */
uint32_t ssd1306_failed_since_ms(void);    /* 0 if not failed; otherwise the time failure started */
uint8_t ssd1306_addr(void);
uint8_t ssd1306_variant(void);
const oled_stats_t *ssd1306_stats(void);
const char *ssd1306_state_str(oled_state_t s);
#endif
