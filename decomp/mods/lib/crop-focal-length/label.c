#include "fm_crop_focal_length.h"

/* Lens equivalents stay below 1,000 mm (100,000) and factors at or below
 * 10.00x (1000), so the product fits 32 bits. */
uint32_t FM_CropFocalLength_equivalent(uint32_t lens_hundredths, unsigned int zoom_hundredths)
{
    if (!lens_hundredths || !zoom_hundredths) return 0;
    return (lens_hundredths * zoom_hundredths + 5000u) / 10000u;
}

/* Writes the caption backwards from the end of a scratch buffer. */
static char *put(char *at, const char *text)
{
    const char *end = text;
    while (*end) ++end;
    while (end != text) *--at = *--end;
    return at;
}

static char *put_number(char *at, uint32_t value)
{
    do {
        *--at = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    return at;
}

/* "1.40x": a factor in hundredths, always with two decimals. */
static char *put_factor(char *at, unsigned int zoom)
{
    at = put(at, "x");
    *--at = (char)('0' + zoom % 10u);
    *--at = (char)('0' + zoom / 10u % 10u);
    *--at = '.';
    return put_number(at, zoom / 100u);
}

size_t FM_CropFocalLength_label(char *out, size_t capacity, uint32_t lens_hundredths,
                                unsigned int zoom_hundredths)
{
    char scratch[32];
    char *end = scratch + sizeof scratch, *at = end;
    uint32_t equivalent = FM_CropFocalLength_equivalent(lens_hundredths, zoom_hundredths);
    size_t used = 0;
    if (!out || !capacity) return 0;
    if (!equivalent) {
        at = put_factor(at, zoom_hundredths);
    } else {
        if (zoom_hundredths != 100u)
            at = put(put_factor(put(at, ")"), zoom_hundredths), " (");
        at = put_number(put(at, "mm"), equivalent);
    }
    if ((size_t)(end - at) < capacity)
        for (; at != end; ++at) out[used++] = *at;
    out[used] = 0;
    return used;
}
