#ifndef FM_HALATION_CURVES_H
#define FM_HALATION_CURVES_H

#include <stdint.h>

/* ---- Table math: integer log2 / exp2 (prepare only). ---- */

/* log2(n), Q24, for n >= 1. */
static int32_t log2_q24(uint32_t n)
{
    uint32_t p = 31, i;
    uint64_t m;
    int32_t result;
    while (!(n >> p)) --p;
    m = p <= 30 ? (uint64_t)n << (30 - p) : (uint64_t)n >> 1;      /* [1, 2) in Q30 */
    result = (int32_t)(p << 24);
    for (i = 0; i < 24; ++i) {
        m = (m * m) >> 30;
        if (m >= (2ull << 30)) { m >>= 1; result += 1 << (23 - i); }
    }
    return result;
}

/* 2^(2^-i) in Q30, i = 1..24. */
static const uint32_t root_powers[24] = {
    1518500250u, 1276901417u, 1170923762u, 1121280436u, 1097253708u, 1085434106u,
    1079572136u, 1076653033u, 1075196443u, 1074468888u, 1074105294u, 1073923544u,
    1073832680u, 1073787251u, 1073764537u, 1073753181u, 1073747502u, 1073744663u,
    1073743244u, 1073742534u, 1073742179u, 1073742001u, 1073741913u, 1073741868u
};

/* round(65535 * 2^y) for y <= 0 in Q24. */
static uint32_t exp2_q16(int32_t y)
{
    uint32_t whole = (uint32_t)((-(int64_t)y + (1 << 24) - 1) >> 24), fraction, i;
    uint64_t r = 1ull << 30;
    if (whole > 40) return 0;
    fraction = (uint32_t)(y + (int32_t)(whole << 24));             /* [0, 2^24) */
    for (i = 0; i < 24; ++i)
        if (fraction & (1u << (23 - i))) r = (r * root_powers[i]) >> 30;
    r >>= whole;
    return (uint32_t)((r * 65535 + (1u << 29)) >> 30);
}

#endif
