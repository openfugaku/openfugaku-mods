#include "fm_still_align.h"
#include <string.h>

/* A row is rendered in pieces of 64 pixels. A piece moves as one block, by its
 * centre's movement in sixteenths of a pixel, with bilinear weights. */
enum { PIECE = 64, PAIRS = PIECE / 2, BORDER = FM_STILL_ALIGN_BORDER };

struct piece_row { uint8_t y[PIECE + 8], cb[PAIRS + 4], cr[PAIRS + 4]; };

static void unpack(const uint8_t *restrict in, struct piece_row *restrict out)
{
    int i;
    for (i = 0; i < PAIRS + 4; ++i) {
        out->y[2 * i] = in[4 * i];
        out->y[2 * i + 1] = in[4 * i + 1];
        out->cb[i] = in[4 * i + 2];
        out->cr[i] = in[4 * i + 3];
    }
}

static void blend(uint8_t *restrict out, const uint8_t *restrict a, const uint8_t *restrict b,
                  unsigned int count, unsigned int fx, unsigned int fy)
{
    const uint16_t w00 = (uint16_t)((16 - fx) * (16 - fy)), w01 = (uint16_t)(fx * (16 - fy));
    const uint16_t w10 = (uint16_t)((16 - fx) * fy), w11 = (uint16_t)(fx * fy);
    unsigned int i;
    for (i = 0; i < count; ++i)
        out[i] = (uint8_t)((uint16_t)(a[i] * w00 + a[i + 1] * w01 + b[i] * w10 + b[i + 1] * w11 + 128) >> 8);
}

static void render(const struct FM_StillPicture *picture, uint8_t *out, unsigned int x,
                   unsigned int y, unsigned int pixels, const int32_t m[6])
{
    struct piece_row rows[2];
    uint8_t luma[PIECE], cb[PAIRS], cr[PAIRS];
    int64_t centre = x + PIECE / 2;
    int32_t u = (int32_t)((m[0] * centre + m[1] * (int64_t)y + m[4] - centre * 65536 + 2048) >> 12);
    int32_t v = (int32_t)((m[2] * centre + m[3] * (int64_t)y + m[5] - (int64_t)y * 65536 + 2048) >> 12);
    int32_t left = (int32_t)x + (u >> 4), top = (int32_t)y + (v >> 4);
    /* A chroma sample covers two pixels, so its step is u / 32 of one. */
    int32_t chroma = ((int32_t)x / 2) * 32 + u, pair = left >> 1;
    unsigned int i, pairs = pixels / 2, skip = (unsigned int)(chroma >> 5) - (unsigned int)pair;
    const uint8_t *in = picture->data + top * (int32_t)picture->stride + pair * 4;
    unpack(in, &rows[0]);
    unpack(in + picture->stride, &rows[1]);
    blend(luma, rows[0].y + (left & 1), rows[1].y + (left & 1), pixels, (unsigned int)u & 15, (unsigned int)v & 15);
    blend(cb, rows[0].cb + skip, rows[1].cb + skip, pairs, ((unsigned int)chroma & 31) >> 1, (unsigned int)v & 15);
    blend(cr, rows[0].cr + skip, rows[1].cr + skip, pairs, ((unsigned int)chroma & 31) >> 1, (unsigned int)v & 15);
    for (i = 0; i < pairs; ++i) {
        out[4 * i] = luma[2 * i];
        out[4 * i + 1] = luma[2 * i + 1];
        out[4 * i + 2] = cb[i];
        out[4 * i + 3] = cr[i];
    }
}

void FM_StillAlign_rows(const struct FM_StillPicture *reference,
    const struct FM_StillPicture *picture, const struct FM_StillPicture *output,
    const int32_t matrix[6], unsigned int first, unsigned int rows)
{
    unsigned int width = output->width, y, x;
    for (y = first; y < first + rows; ++y) {
        const uint8_t *same = reference->data + y * reference->stride;
        uint8_t *out = output->data + y * output->stride;
        if (y < BORDER || y >= output->height - BORDER) {
            memcpy(out, same, width * 2);
            continue;
        }
        memcpy(out, same, BORDER * 2);
        for (x = BORDER; x < width - BORDER; x += PIECE) {
            unsigned int left = width - BORDER - x;
            render(picture, out + x * 2, x, y, left < PIECE ? left : PIECE, matrix);
        }
        memcpy(out + (width - BORDER) * 2, same + (width - BORDER) * 2, BORDER * 2);
    }
}
