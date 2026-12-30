/* __aeabi_uldivmod for X-Processor Pro mod builds, which link no compiler runtime archive
 * (decomp/tools/mod_xpp.py; X70 builds link the pinned one, lib/compiler-runtime). lib/halation's
 * Q8 spread scale divides 64-bit sums; lib/mist (MIST FILTER) divides 64-bit sums per cell, signed and unsigned
 * (__aeabi_ldivmod: quotient toward zero, remainder with the numerator's sign). ARM Run-time ABI: numerator r0:r1, denominator r2:r3;
 * quotient r0:r1, remainder r2:r3. Division by zero gives quotient ~0 and remainder 0 (the
 * lib/compiler-runtime convention for unsigned division). Core registers only.
 */

/* Shift-subtract over the quotient's bits only (from the numerator's top bit down to the divisor's), so a
 * quotient of k bits takes k + 1 steps: lib/mist's per-cell ratios (a 37-bit sum over a 25-bit luminance) take
 * about 13 instead of 64. Same results as the full 64-step loop. */
static int top_bit(unsigned long long v)
{
    unsigned int hi = (unsigned int)(v >> 32);
    return hi ? 63 - __builtin_clz(hi) : 31 - __builtin_clz((unsigned int)v);
}
unsigned long long xpp_udivmod64(unsigned long long n, unsigned long long d, unsigned long long *remainder)
{
    unsigned long long q = 0;
    int shift;
    if (!d) {
        *remainder = 0;
        return ~0ull;
    }
    if (!(n >> 32) && !(d >> 32)) {
        unsigned int a = (unsigned int)n, b = (unsigned int)d;
        *remainder = a % b;
        return a / b;
    }
    if (n < d) {
        *remainder = n;
        return 0;
    }
    shift = top_bit(n) - top_bit(d);
    d <<= shift;
    for (; shift >= 0; --shift, d >>= 1) {
        q <<= 1;
        if (n >= d) {
            n -= d;
            q |= 1u;
        }
    }
    *remainder = n;
    return q;
}

/* X-Processor 4 stock maps name __aeabi_uldivmod (X-T3 5.11 0x5aec8, X-T4 2.12 0x5ad00: the kernel's
 * ARM routine). The link then uses that address under this symbol but keeps this definition's type,
 * so a Thumb definition sends a Thumb image into stock code in Thumb state. The entries are ARM
 * functions there. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#if defined(__thumb__) && defined(XP4_TARGET)
#define DIVMOD_ENTRY __attribute__((naked, target("arm")))
#else
#define DIVMOD_ENTRY __attribute__((naked))
#endif

DIVMOD_ENTRY void __aeabi_uldivmod(void)
{
    __asm__ volatile(
        "push {r11, lr}\n"
        "sub sp, sp, #16\n"
        "add r12, sp, #8\n"
        "str r12, [sp]\n"
        "bl xpp_udivmod64\n"
        "ldrd r2, r3, [sp, #8]\n"
        "add sp, sp, #16\n"
        "pop {r11, pc}\n");
}

long long xpp_divmod64(long long n, long long d, long long *remainder)
{
    unsigned long long un = n < 0 ? 0ull - (unsigned long long)n : (unsigned long long)n;
    unsigned long long ud = d < 0 ? 0ull - (unsigned long long)d : (unsigned long long)d, r, q;
    q = xpp_udivmod64(un, ud, &r);
    *remainder = n < 0 ? (long long)(0ull - r) : (long long)r;
    return (n < 0) != (d < 0) ? (long long)(0ull - q) : (long long)q;
}

DIVMOD_ENTRY void __aeabi_ldivmod(void)
{
    __asm__ volatile(
        "push {r11, lr}\n"
        "sub sp, sp, #16\n"
        "add r12, sp, #8\n"
        "str r12, [sp]\n"
        "bl xpp_divmod64\n"
        "ldrd r2, r3, [sp, #8]\n"
        "add sp, sp, #16\n"
        "pop {r11, pc}\n");
}
