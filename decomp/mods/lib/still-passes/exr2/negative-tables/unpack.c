#include "fm_still_negative_tables.h"
#include "lz4.h"
#include "packed.h"

_Static_assert(FM_NEGATIVE_UNPACKED == sizeof(struct FM_Negative_entry) * 3 * FM_NEGATIVE_LUT_SIZE + 2 * 256u * 8,
               "generate.py's packed layout");

int FM_StillBorderUnpackNegative(struct FM_Negative_tables *out)
{
    if (sizeof *out < FM_NEGATIVE_UNPACKED ||
        LZ4_decompress_safe((const char *)FM_StillNegative_packed, (char *)out, FM_NEGATIVE_PACKED,
                            FM_NEGATIVE_UNPACKED) != FM_NEGATIVE_UNPACKED)
        return -22;
    FM_Negative_expand(out);
    return 0;
}
