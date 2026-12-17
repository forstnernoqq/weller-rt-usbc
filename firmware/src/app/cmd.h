#ifndef CMD_H
#define CMD_H
#include <stdint.h>
#include <stdbool.h>

/* Commands from the UI / console to the supervisor (§4.6). The UI never touches control parameters. */
typedef enum {
    CMD_NONE = 0,
    CMD_HEATER_TOGGLE,
    CMD_SET_SETPOINT,        /* arg = whole C */
    CMD_BOOST_TOGGLE,
    CMD_STANDBY_TOGGLE,
    CMD_ACK_FAULT,
    CMD_ACTIVITY,            /* any user activity: restarts the idle timers */
    CMD_CAL_ZERO,            /* measure the zero offset (heater must be off) */
    CMD_CAL_POINT_CAPTURE,   /* average the EMF at a stable temperature */
    CMD_CAL_POINT_COMMIT,    /* arg = reference temperature in whole C */
    CMD_CAL_CANCEL,
    CMD_CAL_RESET,
    CMD_PD_RETRY,
    CMD_FACTORY_RESET,
    CMD_TIP_SELECT,          /* arg = TIP_INDEX_* */
    CMD_CAL_CJ_OFFSET,       /* arg = cold-junction offset in 0.01 C */
    CMD_MANUAL_DUTY,         /* bench test: arg = duty permille | seconds << 16; heater from OFF, open loop, <= 10 % */
    CMD_ENTER_UPDATE,        /* USB firmware update: only while the heater is off (v2) */
    CMD_CAL_SOLDER_MODE      /* arg 1/0: a solder-reference calibration is on screen: the uncalibrated setpoint cap rises from 200 to 300 C (expires) */
} cmd_type_t;

typedef struct { uint8_t type; int32_t arg; } cmd_t;

void cmd_init(void);
bool cmd_push(cmd_type_t type, int32_t arg);     /* false if the queue is full */
bool cmd_pop(cmd_t *c);
#endif
