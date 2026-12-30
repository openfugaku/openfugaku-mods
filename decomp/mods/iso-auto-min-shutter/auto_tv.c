#include "min_shutter.h"

#define LOG2_100_Q16 435412u /* log2(100) * 65536, rounded */
#define TV100_MIN 200        /* 1/4 */
#define TV100_MAX 900        /* 1/500 */

/* log2(x) in Q16 for x >= 1, by repeated squaring of the normalized mantissa. */
static unsigned int log2_q16(unsigned int x)
{
    unsigned int n = 31u - (unsigned int)__builtin_clz(x), m, bit, result = n << 16;
    m = n > 30u ? x >> (n - 30u) : x << (30u - n); /* [2^30, 2^31) = [1, 2) */
    for (bit = 1u << 15; bit; bit >>= 1) {
        m = (unsigned int)(((unsigned long long)m * m) >> 30);
        if (m >= 1u << 31) { m >>= 1; result |= bit; }
    }
    return result;
}

int FM_minShutterAutoTv100(unsigned int focal_mm)
{
    unsigned int log2_x = log2_q16(150u * focal_mm);
    int tv = log2_x > LOG2_100_Q16 ? (int)((100ull * (log2_x - LOG2_100_Q16)) >> 16) : 0;
    return tv < TV100_MIN ? TV100_MIN : tv > TV100_MAX ? TV100_MAX : tv;
}
