#ifndef FM_PIXEL_LANES_H
#define FM_PIXEL_LANES_H

/* Two 16-bit lanes a word: ARMv6's parallel instructions, and the same in plain C. */
#if defined(__ARM_ARCH_7A__) || defined(__ARM_ARCH_7R__)
#define LANES_ASM 1
#else
#define LANES_ASM 0
#endif

static inline unsigned int sub16(unsigned int a, unsigned int b)
{
#if LANES_ASM
    unsigned int difference;
    __asm__("usub16 %0, %1, %2" : "=r"(difference) : "r"(a), "r"(b));
    return difference;
#else
    return ((a | 0x80008000u) - (b & 0x7fff7fffu)) ^ ((a ^ ~b) & 0x80008000u);
#endif
}

/* sum plus the squares of both signed lanes */
static inline unsigned int add_squares(unsigned int a, unsigned int sum)
{
#if LANES_ASM
    __asm__("smlad %0, %1, %1, %0" : "+r"(sum) : "r"(a));
    return sum;
#else
    int low = (short)a, high = (int)a >> 16;
    return sum + (unsigned int)(low * low) + (unsigned int)(high * high);
#endif
}

/* sum plus the four bytes of a, two to each lane */
static inline unsigned int add_bytes(unsigned int a, unsigned int sum)
{
#if LANES_ASM
    __asm__("uxtab16 %0, %0, %1\n\tuxtab16 %0, %0, %1, ror #8" : "+&r"(sum) : "r"(a));
    return sum;
#else
    return sum + (a & 0xff00ffu) + (a >> 8 & 0xff00ffu);
#endif
}

/* low half of a, then low half of b */
static inline unsigned int pack(unsigned int a, unsigned int b)
{
#if LANES_ASM
    unsigned int word;
    __asm__("pkhbt %0, %1, %2, lsl #16" : "=r"(word) : "r"(a), "r"(b));
    return word;
#else
    return (a & 0xffffu) | b << 16;
#endif
}

#endif
