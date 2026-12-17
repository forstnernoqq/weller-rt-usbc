#ifndef LOG_H
#define LOG_H
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "../config.h"

enum { LOGL_ERR = 0, LOGL_WRN = 1, LOGL_INF = 2, LOGL_DBG = 3 };

/* Minimal formatter: %d %i %u %x %X %c %s %% with 'l', width, '0' and '-' (no floating point). */
int mini_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
int mini_snprintf(char *buf, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

void log_init(void (*sink)(const char *line, size_t len));
void log_set_level(int level);
int  log_get_level(void);
void log_write(int level, const char *module, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#define LOGE(mod, ...) do { if (LOG_LEVEL >= LOGL_ERR) log_write(LOGL_ERR, mod, __VA_ARGS__); } while (0)
#define LOGW(mod, ...) do { if (LOG_LEVEL >= LOGL_WRN) log_write(LOGL_WRN, mod, __VA_ARGS__); } while (0)
#define LOGI(mod, ...) do { if (LOG_LEVEL >= LOGL_INF) log_write(LOGL_INF, mod, __VA_ARGS__); } while (0)
#define LOGD(mod, ...) do { if (LOG_LEVEL >= LOGL_DBG) log_write(LOGL_DBG, mod, __VA_ARGS__); } while (0)
#endif
