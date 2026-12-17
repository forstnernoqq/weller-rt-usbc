#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdint.h>
#include <stdbool.h>
#include "calib.h"
#include "tip.h"

/* Persistent data in the AT24CS02 (§9). All blocks are kept in a 256-byte RAM shadow; a write-back
 * engine pushes changed 8-byte pages in ascending address order, so every block's CRC (stored in its
 * last bytes) is written last. Settings use two alternating slots with a sequence number. */

#define EE_SIZE        256
#define EE_PAGE        8
#define EE_OFF_HEADER  0x00
#define EE_OFF_SLOT_A  0x10
#define EE_OFF_SLOT_B  0x50
#define EE_OFF_CAL     0x90
#define EE_OFF_TIP     0xC0
#define EE_OFF_COUNTERS 0xF0
#define EE_SLOT_SIZE   64
#define SETTINGS_PAYLOAD 58

#define SET_FLAG_UNIT_F    0x01u
#define SET_FLAG_FLIP      0x02u
#define SET_FLAG_SWAP_UD   0x04u
#define SET_FLAG_AUTO_DIM  0x08u
#define SET_FLAG_AUTO_HEAT 0x10u

#define TIP_INDEX_NONE     0xFF
#define TIP_INDEX_WELLER   0
#define TIP_INDEX_MEASURED 1

typedef struct {
    int16_t  setpoint_c;
    int16_t  standby_temp_c;
    int16_t  max_temp_c;
    int16_t  boost_delta_c;      /* 0 = off */
    uint16_t boost_s;
    uint16_t duty_cap_pm;        /* used if the heater resistance is unknown */
    uint16_t source_max_ma;
    uint16_t heater_r_mohm;      /* 0 = unknown */
    uint8_t  power_limit_w;      /* 0 = use the duty cap */
    uint8_t  standby_min;        /* 0 = off */
    uint8_t  auto_off_min;       /* 0 = off */
    uint8_t  pd_target_v;        /* 9, 12, 15 */
    uint8_t  tip_index;          /* TIP_INDEX_* */
    uint8_t  contrast;           /* 0 LOW, 1 MED, 2 HIGH */
    uint8_t  flags;              /* SET_FLAG_* */
} settings_t;

typedef struct {
    bool (*read)(uint16_t off, uint8_t *dst, uint16_t len);          /* blocking; boot only */
    bool (*page_write)(uint16_t off, const uint8_t *src, uint8_t len);/* start an async write; false if not possible now */
    bool (*busy)(void);                                              /* a page write is in flight */
    bool (*last_ok)(void);                                           /* result of the last page write */
} store_ops_t;

typedef struct {
    bool eeprom_ok;          /* the read succeeded */
    bool blank;              /* EEPROM is erased: first boot */
    bool settings_defaulted; /* neither slot valid */
    bool cal_defaulted;
    bool tip_defaulted;
    bool corrupted;          /* something non-blank failed its CRC -> warning W01 */
} load_result_t;

void settings_defaults(settings_t *s);
void settings_validate(settings_t *s);
void settings_pack(const settings_t *s, uint8_t out[SETTINGS_PAYLOAD]);
void settings_unpack(settings_t *s, const uint8_t in[SETTINGS_PAYLOAD]);

void settings_init(const store_ops_t *ops);
load_result_t settings_load(void);

const settings_t *settings_get(void);
void settings_update(const settings_t *s, uint32_t now_ms);   /* validates, copies, schedules a save in 3 s */
const cal_t *cal_get(void);
void cal_store(const cal_t *c);                                /* scheduled immediately */
/* Active tip profile: the measured profile if selected and valid, else WELLER RT (linear placeholder). */
const tip_profile_t *tip_get(void);
void tip_store_measured(const tip_profile_t *t);               /* also selects TIP_INDEX_MEASURED */
bool settings_has_measured_tip(void);
void settings_set_display_variant(uint8_t idx, uint8_t addr7);
bool settings_get_display_variant(uint8_t *idx, uint8_t *addr7);
void settings_factory_reset(uint32_t now_ms);

/* First-run gate: profile chosen and calibrated (zero + gain, or a measured profile). */
bool settings_tip_ready(void);
/* Minimum to allow heating at all: a profile is chosen and the zero offset is calibrated. Until the tip is fully
 * calibrated the supervisor limits the indicated temperature to 200 C so that the calibration points can be taken. */
bool settings_tip_usable(void);

/* counters block */
typedef struct { uint16_t boots; uint32_t heater_minutes; uint8_t last_fault; uint8_t last_reset; } counters_t;
const counters_t *counters_get(void);
void counters_store(const counters_t *c);

/* Main-loop service: debounce, compose a slot, drive the write-back engine. */
void settings_task(uint32_t now_ms);
bool settings_save_pending(void);          /* anything not yet written */
uint8_t settings_shadow_byte(uint16_t off);/* tests / diagnostics */

#endif
