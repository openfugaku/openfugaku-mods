/* A packed table's words (packed.h). No firmware calls. */
#include "packed.h"
#include "lz4.h"

#define B_STEP (17u * 17u)

int film_tables_unpack(const unsigned char *packed, unsigned int size, unsigned char *scratch, unsigned int *out)
{
    static const unsigned char shift[3] = {0, 11, 21};
    static const unsigned short mask[3] = {2047, 1023, 2047};
    const unsigned char *high = scratch + 3u * FILM_TABLES_NODES;
    unsigned int i, k;
    if (LZ4_decompress_safe((const char *)packed, (char *)scratch, (int)size, (int)FILM_TABLES_PACKED_SCRATCH) !=
        (int)FILM_TABLES_PACKED_SCRATCH)
        return -22;
    for (i = 0; i != FILM_TABLES_NODES; ++i) {
        unsigned int before = i >= B_STEP ? out[i - B_STEP] : 0, word = 0;
        for (k = 0; k != 3; ++k) {
            unsigned int j = k * FILM_TABLES_NODES + i;
            word |= ((before >> shift[k]) + (scratch[j] | (unsigned int)high[j] << 8) & mask[k]) << shift[k];
        }
        out[i] = word;
    }
    return 0;
}
