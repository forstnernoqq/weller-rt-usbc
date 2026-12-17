#ifndef RINGBUF_H
#define RINGBUF_H
#include <stdint.h>
#include <stdbool.h>

/* Single-producer / single-consumer byte ring. Size must be a power of two.
 * Safe between an ISR and the main loop on a Cortex-M0+ (16-bit aligned volatile indices). */
typedef struct {
    uint8_t *buf;
    uint16_t mask;
    volatile uint16_t head;   /* written by the producer */
    volatile uint16_t tail;   /* written by the consumer */
} ringbuf_t;

void rb_init(ringbuf_t *rb, uint8_t *storage, uint16_t size_pow2);
bool rb_put(ringbuf_t *rb, uint8_t b);        /* false if full */
bool rb_get(ringbuf_t *rb, uint8_t *b);       /* false if empty */
uint16_t rb_count(const ringbuf_t *rb);
uint16_t rb_free(const ringbuf_t *rb);
void rb_clear(ringbuf_t *rb);
#endif
