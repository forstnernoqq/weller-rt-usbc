#ifndef TEST_H
#define TEST_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int g_fail, g_checks;

#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); g_checks++; \
    if (_a != _b) { g_fail++; printf("  FAIL %s:%d: %s == %s  (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_NEAR(a, b, tol) do { long long _a = (long long)(a), _b = (long long)(b), _t = (long long)(tol); g_checks++; \
    long long _d = _a > _b ? _a - _b : _b - _a; \
    if (_d > _t) { g_fail++; printf("  FAIL %s:%d: %s ~ %s  (%lld vs %lld, tol %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b, _t); } } while (0)
#define CHECK_STR(a, b) do { g_checks++; if (strcmp((a), (b)) != 0) { g_fail++; \
    printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

#define RUN(fn) do { int _f = g_fail; fn(); printf("%s %s\n", g_fail == _f ? "[ ok ]" : "[FAIL]", #fn); } while (0)
#define TEST_DONE() do { printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0; } while (0)
#endif
