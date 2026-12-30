/* x70_osd_tint (x70_osd_image.h). No firmware calls. */
#include "x70_osd_image.h"
#include "lz4.h"

int x70_osd_tint(unsigned char *pixels, const unsigned char *packed, unsigned int packed_bytes, unsigned int count,
                 unsigned int rgb)
{
    /* The coverage unpacks into the sheet's last quarter; pixel i reads byte 3 * count + i before it writes bytes
     * 4 * i to 4 * i + 3, which are at most that byte. */
    const unsigned char *coverage = pixels + 3 * count;
    if (LZ4_decompress_safe((const char *)packed, (char *)pixels + 3 * count, (int)packed_bytes, (int)count) !=
        (int)count)
        return -22;
    for (; count; count--, pixels += 4) {
        unsigned char a = *coverage++;
        pixels[0] = a;
        pixels[1] = (unsigned char)rgb;
        pixels[2] = (unsigned char)(rgb >> 8);
        pixels[3] = (unsigned char)(rgb >> 16);
    }
    return 0;
}
