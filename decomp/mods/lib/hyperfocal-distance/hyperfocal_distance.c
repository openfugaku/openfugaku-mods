#include "fm_hyperfocal.h"

static int reaches_hyperfocal(unsigned int distance, unsigned int focal_tenths,
    unsigned long long denominator, unsigned long long numerator)
{
    unsigned long long high, low;
    unsigned int factor;
    unsigned int span = distance * 10;
    if (span <= focal_tenths) return 0;
    factor = span - focal_tenths;
    /* The product's high half overflows a 64-bit word when the denominator's
     * high half times the factor, plus the low half's carry, exceeds 32 bits.
     * That product is above the bounded numerator, so it also satisfies the
     * comparison; the split keeps libgcc's overflow helper out of the library. */
    high = (denominator >> 32) * factor;
    low = (unsigned long long)(unsigned int)denominator * factor;
    if (high + (low >> 32) > 0xffffffffu) return 1;
    return ((high << 32) + low) >= numerator;
}

int FM_hyperfocalMm(unsigned int focal_tenths, unsigned int f_number_100, int coc_um,
                    unsigned int *mm)
{
    unsigned long long denominator, numerator;
    unsigned int low = 1, high = FM_HYPERFOCAL_MM_MAXIMUM;
    if (!mm || !focal_tenths || focal_tenths >= 65535 ||
        !f_number_100 || f_number_100 >= 65535 || coc_um <= 0) return 0;
    denominator = (unsigned long long)f_number_100 * (unsigned int)coc_um;
    numerator = (unsigned long long)focal_tenths * focal_tenths * 10000;
    /* Find the first mm satisfying (10*d-f)*N*c >= 10000*f^2: exactly
     * ceil(H), in at most 16 comparisons, with no 64-bit divide or floating
     * point in freestanding code. */
    if (!reaches_hyperfocal(high, focal_tenths, denominator, numerator)) return 0;
    while (low < high) {
        unsigned int middle = low + (high - low) / 2;
        if (reaches_hyperfocal(middle, focal_tenths, denominator, numerator)) high = middle;
        else low = middle + 1;
    }
    *mm = low;
    return 1;
}
