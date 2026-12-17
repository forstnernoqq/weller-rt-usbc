#include "led.h"

bool led_pattern(sup_state_t st, uint32_t now)
{
    switch (st) {
    case SUP_BOOT:
    case SUP_PD_WAIT: return (now % 500u) < 250u;
    case SUP_HEAT:    return (now % 250u) < 125u;
    case SUP_REG:     return true;
    case SUP_STBY:    return (now % 2000u) < 100u;
    case SUP_FAULT:   return (now % 125u) < 62u;
    case SUP_UPDATE:  return true;
    case SUP_OFF:
    default:          return (now % 3000u) < 30u;
    }
}
