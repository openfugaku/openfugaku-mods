#include "fm_xlut.h"

/* XLUT v1 and the integer grading rule are documented in Fuji Xcape's
 * tools/lut/xlut.py. See README.md for the pinned reference and format. */
enum { STEP = 128, STRIDE_Y = 17 * 17, STRIDE_CB = 17, STRIDE_CR = 1 };
#define LANE ((UINT64_C(1) << 21) - 1)

static uint32_t read32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t read64(const unsigned char *p)
{
    return (uint64_t)read32(p) | (uint64_t)read32(p + 4) << 32;
}

enum FM_Xlut_result FM_Xlut_init(struct FM_Xlut *context, uint64_t *nodes,
                                size_t capacity, const void *input, size_t bytes)
{
    const unsigned char *p = input;
    uint32_t sum = 0;
    size_t i;
    if (!context) return FM_XLUT_ARGUMENT;
    context->nodes = NULL;
    if (!nodes || !p || capacity < FM_XLUT_NODES ||
        (uintptr_t)nodes % _Alignof(uint64_t)) return FM_XLUT_ARGUMENT;
    if (bytes != FM_XLUT_FILE_BYTES) return FM_XLUT_SIZE;
    /* Permit exact payload reuse, but refuse partial aliases whose decode
     * would overwrite unread input. Subtraction avoids pointer-end overflow. */
    uintptr_t n = (uintptr_t)nodes, f = (uintptr_t)p;
    if (n != f + FM_XLUT_HEADER_BYTES &&
        (n >= f ? n - f < bytes : f - n < FM_XLUT_NODES * sizeof *nodes))
        return FM_XLUT_ARGUMENT;
    if (p[0] != 'X' || p[1] != 'L' || p[2] != 'U' || p[3] != 'T' ||
        p[4] != 1 || p[5] != 0 || p[6] != FM_XLUT_GRID || p[7] != 0 ||
        read32(p + 8) != FM_XLUT_NODES) return FM_XLUT_HEADER;
    for (i = 0; i < FM_XLUT_NODES; ++i) {
        uint64_t node = read64(p + FM_XLUT_HEADER_BYTES + i * 8);
        /* The range also guarantees packed multiply-adds cannot carry from
         * one 21-bit channel into another. Bit 63 is not part of any lane. */
        if ((node & LANE) > FM_XLUT_MAX_LANE ||
            ((node >> 21) & LANE) > FM_XLUT_MAX_LANE ||
            (node >> 42) > FM_XLUT_MAX_LANE) return FM_XLUT_NODE;
        sum += (uint32_t)node + (uint32_t)(node >> 32);
    }
    if (sum != read32(p + 12)) return FM_XLUT_CHECKSUM;
    for (i = 0; i < 32; ++i) context->title[i] = (char)p[16 + i];
    context->title[32] = 0;
    for (i = 0; i < FM_XLUT_NODES; ++i)
        nodes[i] = read64(p + FM_XLUT_HEADER_BYTES + i * 8);
    for (i = 0; i < 256; ++i) {
        unsigned int position = (unsigned int)(i * 16 * STEP * 2 + 255) / 510;
        unsigned int lower = position / STEP, weight = position % STEP;
        if (lower == 16) lower = 15, weight = STEP;
        context->axis[0][i] = lower * STRIDE_Y | weight << 16;
        context->axis[1][i] = lower * STRIDE_CB | weight << 16;
        context->axis[2][i] = lower * STRIDE_CR | weight << 16;
        context->linear[i] = (uint16_t)(lower * STEP + weight);
    }
    for (i = 0; i < 512; ++i)
        context->clamp[i] = (uint8_t)(i < 128 ? 0 : i > 383 ? 255 : i - 128);
    context->nodes = nodes;
    return FM_XLUT_OK;
}

static unsigned int clamp8(int value)
{
    return (unsigned int)(value < 0 ? 0 : value > 255 ? 255 : value);
}

/* Portable floor division, including negative slope extrapolation; avoid
 * relying on an implementation-defined signed right shift. */
static int floor2048(int value)
{
    return value >= 0 ? value / 2048 : -((-value + 2047) / 2048);
}

static void grade(const struct FM_Xlut *context, unsigned char *row, size_t bytes)
{
    uint32_t previous_input = 0, previous_output = 0;
    for (size_t i = 0; i < bytes; i += 4) {
        uint32_t input = read32(row + i), output;
        if (i && input == previous_input) {
            output = previous_output;
        } else {
            unsigned int y0 = input & 255u, y1 = (input >> 8) & 255u;
            unsigned int mean = (y0 + y1 + 1) / 2;
            unsigned int axis[3] = {context->axis[0][mean],
                context->axis[1][(input >> 16) & 255u], context->axis[2][input >> 24]};
            unsigned int stride[3] = {STRIDE_Y, STRIDE_CB, STRIDE_CR};
            unsigned int base = (axis[0] + axis[1] + axis[2]) & 65535u;
            /* Stable descending weights: ties keep Y, Cb, Cr order. */
            for (unsigned int k = 1; k < 3; ++k) {
                unsigned int a = axis[k], s = stride[k], j = k;
                while (j && (a >> 16) > (axis[j - 1] >> 16)) {
                    axis[j] = axis[j - 1];
                    stride[j] = stride[j - 1];
                    --j;
                }
                axis[j] = a;
                stride[j] = s;
            }
            unsigned int f1 = axis[0] >> 16, f2 = axis[1] >> 16, f3 = axis[2] >> 16;
            const uint64_t *node = context->nodes + base;
            uint64_t corner[4] = {node[0], node[stride[0]], node[stride[0] + stride[1]],
                node[STRIDE_Y + STRIDE_CB + STRIDE_CR]};
            uint64_t blend = corner[0] * (STEP - f1) + corner[1] * (f1 - f2) +
                corner[2] * (f2 - f3) + corner[3] * f3;
            unsigned int edge = stride[0] == STRIDE_Y ? 0 : stride[1] == STRIDE_Y ? 1 : 2;
            int slope = (int)(corner[edge + 1] & LANE) - (int)(corner[edge] & LANE);
            int luma = (int)(blend & LANE) + 1024, center = context->linear[mean];
            unsigned int a = clamp8(floor2048(luma + slope * ((int)context->linear[y0] - center)) - 128);
            unsigned int b = clamp8(floor2048(luma + slope * ((int)context->linear[y1] - center)) - 128);
            output = a | b << 8 |
                (uint32_t)context->clamp[(((blend >> 21) & LANE) + 1024) >> 11] << 16 |
                (uint32_t)context->clamp[(((blend >> 42) & LANE) + 1024) >> 11] << 24;
        }
        row[i] = (unsigned char)output;
        row[i + 1] = (unsigned char)(output >> 8);
        row[i + 2] = (unsigned char)(output >> 16);
        row[i + 3] = (unsigned char)(output >> 24);
        previous_input = input;
        previous_output = output;
    }
}

enum FM_Xlut_result FM_Xlut_row(const struct FM_Xlut *context, void *row, size_t bytes)
{
    if (!context || !context->nodes || (bytes && !row)) return FM_XLUT_ARGUMENT;
    if (bytes % 4) return FM_XLUT_SIZE;
    grade(context, row, bytes);
    return FM_XLUT_OK;
}

enum FM_Xlut_result FM_Xlut_rows(const struct FM_Xlut *context, void *buffer,
                                size_t buffer_bytes, size_t pitch,
                                size_t active_bytes, size_t height)
{
    if (!context || !context->nodes) return FM_XLUT_ARGUMENT;
    if (!height) return FM_XLUT_OK;
    if (!buffer) return FM_XLUT_ARGUMENT;
    if (!active_bytes || active_bytes % 4 || pitch < active_bytes ||
        active_bytes > buffer_bytes || (height - 1) > (buffer_bytes - active_bytes) / pitch)
        return FM_XLUT_SIZE;
    unsigned char *row = buffer;
    for (size_t y = 0; y < height; ++y) {
        grade(context, row, active_bytes);
        if (y + 1 < height) row += pitch;
    }
    return FM_XLUT_OK;
}
