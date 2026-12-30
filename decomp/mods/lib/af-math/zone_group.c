/* Runs in stock's own tasks, inside a hook: no VFP or NEON. */
#if defined(A7_CARD_TARGET) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif
#include "af_math.h"

/* A tenth, rounded to nearest with halves away from zero, as the X-H1 2.15 does. */
static int tenth(int value)
{
    int q = value / 10, r = value % 10;
    return r > 4 ? q + 1 : r < -4 ? q - 1 : q;
}

int af_math_zone_group(short *p, int count, int tolerance, int need, int *mean)
{
    int i, k, first, sum, n;
    if (need < 1) need = 1;
    for (i = 1; i < count; ++i) {       /* largest first */
        short v = p[i];
        for (k = i; k > 0 && p[k - 1] < v; --k) p[k] = p[k - 1];
        p[k] = v;
    }
    for (first = 0; first + need <= count; ++first) {
        if (p[first] - p[first + need - 1] > tolerance) continue;
        for (k = first, sum = 0; k < first + need; ++k) sum += p[k];
        for (n = need; k < count && p[first] - p[k] <= tolerance; ++k, ++n) sum += p[k];
        *mean = tenth(sum * 10 / n);
        return 1;
    }
    return 0;
}
