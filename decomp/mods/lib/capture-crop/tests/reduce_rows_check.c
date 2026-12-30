#include "fm_crop_rows.h"
#include <assert.h>
#include <string.h>

enum { PITCH = 43, ROW_BYTES = 36, START = 3, HEIGHT = 213 };
static _Alignas(4) uint8_t original[PITCH * HEIGHT], plane[PITCH * HEIGHT];

/* Scalar reference on the untouched picture. Accumulate one tick of
 * coverage at a time, independent of the packed-pair implementation. */
static void check_pitch(unsigned int input, unsigned int output, unsigned int pitch, unsigned int start)
{
    memcpy(plane, original, sizeof plane);
    assert(FM_crop_reduce_rows(plane + start, pitch, ROW_BYTES / 2, input, output));
    for (unsigned int y = 0; y < output; ++y) {
        unsigned int coverage[HEIGHT] = {0};
        for (unsigned int i = 0; i < input; ++i)
            ++coverage[(y * input + i) / output];
        for (unsigned int x = start; x < start + ROW_BYTES; ++x) {
            unsigned int total = 0, sum = 0;
            for (unsigned int s = 0; s < input; ++s) {
                if (!coverage[s]) continue;
                unsigned int w = (coverage[s] * 256 + input / 2) / input;
                if (s == ((y + 1) * input - 1) / output || w > 256 - total)
                    w = 256 - total;
                total += w;
                sum += original[s * pitch + x] * w;
            }
            assert(plane[y * pitch + x] == (sum + 128) / 256);
        }
        assert(!memcmp(plane + y * pitch, original + y * pitch, start));
        unsigned int end = y * pitch + start + ROW_BYTES;
        assert(!memcmp(plane + end, original + end, pitch - start - ROW_BYTES));
    }
    assert(!memcmp(plane + output * pitch, original + output * pitch, (HEIGHT - output) * pitch));
}

static void check(unsigned int input, unsigned int output)
{
    check_pitch(input, output, PITCH, START);
    check_pitch(input, output, 40, 4);
    check_pitch(input, output, 40, 1);
    check_pitch(input, output, PITCH, 4);
}

int main(void)
{
    for (unsigned int i = 0; i < sizeof original; ++i)
        original[i] = (i * 41 + (i / PITCH) * 133) ^ (i >> 3);
    const unsigned int factors[] = {125, 133, 150, 160, 180, 200};
    for (unsigned int i = 0; i < 6; ++i)
        check(HEIGHT, (HEIGHT * 100 + factors[i] / 2) / factors[i]);
    check(200, 96);
    check(48, 16);
    check(3, 2);
    memset(original, 255, sizeof original);
    check(213, 107);
    memcpy(plane, original, sizeof plane);
    assert(FM_crop_rows_valid(15456, 7728, 5152, 2576));
    assert(!FM_crop_rows_valid(15456, 7728, 0, 0));
    assert(!FM_crop_rows_valid(15456, 7728, 16385, 8192));
    assert(!FM_crop_reduce_rows(plane, PITCH, 17, 10, 5));
    assert(!FM_crop_reduce_rows(plane, 35, 18, 10, 5));
    assert(!FM_crop_reduce_rows(plane, PITCH, 18, 10, 10));
    assert(!FM_crop_reduce_rows(plane, PITCH, 18, 10, 3));
    assert(!FM_crop_reduce_rows(plane, UINT32_MAX, 18, 10, 5));
    assert(!memcmp(plane, original, sizeof plane));
}
