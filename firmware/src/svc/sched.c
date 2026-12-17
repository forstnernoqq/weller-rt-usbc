#include "sched.h"
#include "../lib/fixed.h"

void sched_init(sched_task_t *tasks, size_t n, uint32_t now_ms)
{
    for (size_t i = 0; i < n; i++) tasks[i].next_due = now_ms + tasks[i].period_ms;
}

int sched_run(sched_task_t *tasks, size_t n, uint32_t now_ms)
{
    int ran = 0;
    for (size_t i = 0; i < n; i++) {
        if (time_reached(now_ms, tasks[i].next_due)) {
            tasks[i].next_due += tasks[i].period_ms;
            /* never try to catch up a long stall with a burst of runs */
            if (time_reached(now_ms, tasks[i].next_due)) tasks[i].next_due = now_ms + tasks[i].period_ms;
            tasks[i].fn(now_ms);
            ran++;
        }
    }
    return ran;
}

void timer_start(soft_timer_t *t, uint32_t now_ms, uint32_t ms) { t->deadline = now_ms + ms; t->active = 1; }
void timer_stop(soft_timer_t *t) { t->active = 0; }
int timer_expired(soft_timer_t *t, uint32_t now_ms)
{
    if (t->active && time_reached(now_ms, t->deadline)) { t->active = 0; return 1; }
    return 0;
}
