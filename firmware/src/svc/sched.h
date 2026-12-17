#ifndef SCHED_H
#define SCHED_H
#include <stdint.h>
#include <stddef.h>

/* Cooperative scheduler: a table of periodic tasks run from the main loop (§4.5). */
typedef struct {
    const char *name;
    uint32_t period_ms;
    uint32_t next_due;
    void (*fn)(uint32_t now_ms);
} sched_task_t;

void sched_init(sched_task_t *tasks, size_t n, uint32_t now_ms);
/* Runs every task that is due (at most once each). Returns the number of tasks run. */
int sched_run(sched_task_t *tasks, size_t n, uint32_t now_ms);

/* Simple soft timer. */
typedef struct { uint32_t deadline; uint8_t active; } soft_timer_t;
void timer_start(soft_timer_t *t, uint32_t now_ms, uint32_t ms);
void timer_stop(soft_timer_t *t);
int timer_expired(soft_timer_t *t, uint32_t now_ms);   /* one-shot: returns 1 once */
#endif
