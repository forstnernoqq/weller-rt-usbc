#include "ringbuf.h"

void rb_init(ringbuf_t *rb, uint8_t *storage, uint16_t size_pow2)
{
    rb->buf = storage;
    rb->mask = (uint16_t)(size_pow2 - 1u);
    rb->head = 0;
    rb->tail = 0;
}

uint16_t rb_count(const ringbuf_t *rb)
{
    return (uint16_t)((rb->head - rb->tail) & rb->mask);
}

uint16_t rb_free(const ringbuf_t *rb)
{
    return (uint16_t)(rb->mask - rb_count(rb));
}

bool rb_put(ringbuf_t *rb, uint8_t b)
{
    uint16_t h = rb->head;
    uint16_t n = (uint16_t)((h + 1u) & rb->mask);
    if (n == rb->tail) return false;
    rb->buf[h] = b;
    rb->head = n;
    return true;
}

bool rb_get(ringbuf_t *rb, uint8_t *b)
{
    uint16_t t = rb->tail;
    if (t == rb->head) return false;
    *b = rb->buf[t];
    rb->tail = (uint16_t)((t + 1u) & rb->mask);
    return true;
}

void rb_clear(ringbuf_t *rb)
{
    rb->tail = rb->head;
}
