#include "cmd.h"
#define QN 8
static cmd_t g_q[QN];
static volatile uint8_t g_h, g_t;
void cmd_init(void) { g_h = g_t = 0; }
bool cmd_push(cmd_type_t type, int32_t arg)
{
    uint8_t n = (uint8_t)((g_h + 1u) % QN);
    if (n == g_t) return false;
    g_q[g_h].type = (uint8_t)type; g_q[g_h].arg = arg;
    g_h = n;
    return true;
}
bool cmd_pop(cmd_t *c)
{
    if (g_t == g_h) return false;
    *c = g_q[g_t];
    g_t = (uint8_t)((g_t + 1u) % QN);
    return true;
}
