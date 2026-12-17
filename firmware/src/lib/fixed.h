#ifndef FIXED_H
#define FIXED_H
#include <stdint.h>
#include <stdbool.h>

static inline int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int64_t clamp_i64(int64_t v, int64_t lo, int64_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* saturate a 64-bit value into int32 */
static inline int32_t sat_i32(int64_t v)
{
    return (int32_t)clamp_i64(v, INT32_MIN, INT32_MAX);
}

/* rounded division, symmetric around zero; d must be > 0 */
static inline int64_t div_round_i64(int64_t n, int64_t d)
{
    return (n >= 0) ? (n + d / 2) / d : -((-n + d / 2) / d);
}

/* wrap-safe "now has reached deadline" for 32-bit millisecond counters */
static inline bool time_reached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

static inline int32_t abs_i32(int32_t v) { return v < 0 ? -v : v; }
static inline int32_t min_i32(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t max_i32(int32_t a, int32_t b) { return a > b ? a : b; }

#endif
