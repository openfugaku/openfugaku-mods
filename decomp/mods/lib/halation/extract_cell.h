/* One row of a cell by the even rule (FM_HALATION_EVEN): what extract_row.c, the cut cells of halation.c and the ARM loops
 * (extract_row.S, lanes.S) all sum. High half: the excess weighed by chroma, low half: the linear luma.
 *
 * The even light starts at codes a whole sky has, so weighing every pair by its chroma would cost a day photo more than
 * its glow. Only a row with a light in it (two words' entries of CELL_CLIPPED or more together, about code 235 for all
 * four samples or one from 245) is weighed pair by pair. In any other row the middle pair's chroma stands for all: the
 * glow is the same to about a code. */
#ifndef X70_HALATION_EXTRACT_CELL_H
#define X70_HALATION_EXTRACT_CELL_H

#define CELL_CLIPPED (512u << 16)

static inline unsigned int chroma_weight(unsigned int pixel)
{
    unsigned int cb = (pixel >> 16) & 255, cr = pixel >> 24;
    unsigned int a = cb > 128 ? cb - 128 : 128 - cb, b = cr > 128 ? cr - 128 : 128 - cr;
    unsigned int weight = 256 - 2 * (a > b ? a : b);
    return weight < 64 ? 64 : weight;
}

static inline unsigned int cell_sum(const unsigned int *row, unsigned int words, const unsigned int *table)
{
    unsigned int all = 0, excess = 0, light = 0, i, two = 0;
    for (i = 0; i < words; ++i) {
        unsigned int v = table[row[i] & 255] + table[row[i] >> 8 & 255];
        all += v;
        two = i & 1 ? two + v : v;
        light |= two >= CELL_CLIPPED;
    }
    if (all < 65536) return all;
    if (!light) return (((all >> 16) * chroma_weight(row[words / 2])) >> 8) << 16 | (all & 65535);
    for (i = 0; i < words; ++i) {
        unsigned int weight = chroma_weight(row[i]);
        excess += ((table[row[i] & 255] >> 16) * weight) >> 8;
        excess += ((table[row[i] >> 8 & 255] >> 16) * weight) >> 8;
    }
    return excess << 16 | (all & 65535);
}

#endif
