/* Packing the list the defect unit reads (strips.h). */
#include "strips.h"

/* Factory site table (x % 3, y % 3) -> class | flag << 3; 0 exceptions in
 * 20,794 dumped entries for the class, 1 (a bit flip) for the flag. */
static const unsigned char sites[3][3] = {
    {5, 0 | 8, 1},
    {2, 7, 6},
    {4, 0, 1 | 8},
};

void defect_site(int x, int y, unsigned int *site_class, unsigned int *site_flag)
{
    unsigned int site = sites[x % 3][y % 3];
    *site_class = site & 7;
    *site_flag = site >> 3;
}

static void put(unsigned int *words, int index, int x, int global_x, int y)
{
    unsigned int site_class, site_flag, low, high;
    int bit = index * 34, word = bit >> 5, shift = bit & 31;
    defect_site(global_x, y, &site_class, &site_flag);
    low = (unsigned int)x | site_class << 13 | (unsigned int)y << 17;
    high = site_flag << 1;                      /* bit 32 (attribute) 0, bit 33 the flag */
    words[word] |= low << shift;
    if (shift)
        words[word + 1] |= low >> (32 - shift);
    bit += 32;
    word = bit >> 5;
    shift = bit & 31;
    words[word] |= high << shift;
    if (shift > 30)
        words[word + 1] |= high >> (32 - shift);
}

enum FM_DefectStatus defect_pack(const unsigned int *keys, int count, int seam, unsigned int *strip1,
                                 unsigned int *strip2, struct FM_DefectCounts *counts)
{
    int i, n1 = 0, n2 = 0, both = 0;
    counts->strip[0] = counts->strip[1] = counts->both = 0;
    for (i = 0; i < DEFECT_STRIP_WORDS; i++)
        strip1[i] = strip2[i] = 0;
    if (seam < DEFECT_SEAM_MIN || seam > DEFECT_SEAM_MAX)
        return FM_DEFECTS_NO_SENSOR;
    for (i = 0; i < count; i++) {
        int x = (int)FM_DEFECT_KEY_X(keys[i]), first = x <= seam + DEFECT_STRIP1_PAST_SEAM,
            second = x >= seam + DEFECT_STRIP2_FROM_SEAM;
        n1 += first;
        n2 += second;
        both += first && second;
    }
    if (n1 > DEFECT_STRIP_MAX || n2 > DEFECT_STRIP_MAX) {
        counts->strip[0] = n1;
        counts->strip[1] = n2;
        return FM_DEFECTS_TOO_MANY;
    }
    n1 = n2 = 0;
    /* Keys are sorted by (x, y), and strip 2 is a shift of x: both stay sorted. */
    for (i = 0; i < count; i++) {
        int x = (int)FM_DEFECT_KEY_X(keys[i]), y = (int)FM_DEFECT_KEY_Y(keys[i]);
        if (x <= seam + DEFECT_STRIP1_PAST_SEAM)
            put(strip1, n1++, x, x, y);
        if (x >= seam + DEFECT_STRIP2_FROM_SEAM)
            put(strip2, n2++, x - seam, x, y);
    }
    counts->strip[0] = n1;
    counts->strip[1] = n2;
    counts->both = both;
    return FM_DEFECTS_SET;
}
