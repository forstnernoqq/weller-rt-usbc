#include "log.h"
#include "../bsp/clock.h"
#include <stdbool.h>

static void (*g_sink)(const char *, size_t);
static int g_level = LOG_LEVEL;
static volatile bool g_busy;

static void put(char *buf, size_t n, size_t *pos, char c)
{
    if (*pos + 1 < n) buf[*pos] = c;
    (*pos)++;
}

int mini_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    size_t pos = 0;
    for (; *fmt; fmt++) {
        if (*fmt != '%') { put(buf, n, &pos, *fmt); continue; }
        fmt++;
        bool left = false, zero = false, lng = false;
        int width = 0;
        while (*fmt == '-' || *fmt == '0') { if (*fmt == '-') left = true; else zero = true; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        if (*fmt == 'l') { lng = true; fmt++; }
        char tmp[12];
        int len = 0;
        bool neg = false;
        const char *s = NULL;
        switch (*fmt) {
        case 'd': case 'i': {
            long v = lng ? va_arg(ap, long) : (long)va_arg(ap, int);
            unsigned long u = (v < 0) ? (unsigned long)(-(v + 1)) + 1ul : (unsigned long)v;
            neg = v < 0;
            do { tmp[len++] = (char)('0' + (int)(u % 10ul)); u /= 10ul; } while (u && len < 11);
            break;
        }
        case 'u': {
            unsigned long u = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned);
            do { tmp[len++] = (char)('0' + (int)(u % 10ul)); u /= 10ul; } while (u && len < 11);
            break;
        }
        case 'x': case 'X': {
            unsigned long u = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned);
            const char *dg = (*fmt == 'x') ? "0123456789abcdef" : "0123456789ABCDEF";
            do { tmp[len++] = dg[u & 15ul]; u >>= 4; } while (u && len < 11);
            break;
        }
        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            len = 1;
            /* stored forward */
            s = tmp;
            goto emit_forward;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (len = 0; s[len]; len++) {}
            goto emit_forward;
        case '%':
            put(buf, n, &pos, '%');
            continue;
        default:
            put(buf, n, &pos, '%');
            if (*fmt) put(buf, n, &pos, *fmt); else fmt--;
            continue;
        }
        /* numeric: digits are reversed in tmp */
        {
            int total = len + (neg ? 1 : 0);
            int pad = width > total ? width - total : 0;
            if (!left && !zero) while (pad-- > 0) put(buf, n, &pos, ' ');
            if (neg) put(buf, n, &pos, '-');
            if (!left && zero) while (pad-- > 0) put(buf, n, &pos, '0');
            while (len > 0) put(buf, n, &pos, tmp[--len]);
            if (left) while (pad-- > 0) put(buf, n, &pos, ' ');
            continue;
        }
    emit_forward:
        {
            int pad = width > len ? width - len : 0;
            if (!left) while (pad-- > 0) put(buf, n, &pos, ' ');
            for (int i = 0; i < len; i++) put(buf, n, &pos, s[i]);
            if (left) while (pad-- > 0) put(buf, n, &pos, ' ');
        }
    }
    if (n > 0) buf[pos < n ? pos : n - 1] = '\0';
    return (int)pos;
}

int mini_snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = mini_vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}

void log_init(void (*sink)(const char *, size_t)) { g_sink = sink; g_level = LOG_LEVEL; }
void log_set_level(int level) { g_level = level; }
int  log_get_level(void) { return g_level; }

void log_write(int level, const char *module, const char *fmt, ...)
{
    static const char *const LV[] = { "ERR", "WRN", "INF", "DBG" };
    if (level > g_level || !g_sink || g_busy) return;
    g_busy = true;
    char line[112];
    int n = mini_snprintf(line, sizeof line - 2, "%lu %s %s: ", (unsigned long)millis(), LV[level & 3], module);
    if (n < 0 || (size_t)n > sizeof line - 3) n = (int)sizeof line - 3;
    va_list ap;
    va_start(ap, fmt);
    int m = mini_vsnprintf(line + n, sizeof line - 2 - (size_t)n, fmt, ap);
    va_end(ap);
    size_t total = (size_t)n + (size_t)(m < 0 ? 0 : m);
    if (total > sizeof line - 3) total = sizeof line - 3;
    line[total++] = '\r';
    line[total++] = '\n';
    g_sink(line, total);
    g_busy = false;
}
