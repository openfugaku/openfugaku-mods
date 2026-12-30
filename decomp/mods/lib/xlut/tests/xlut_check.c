#include "fm_xlut.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(unsigned char *p, uint32_t value)
{
    for (unsigned int k = 0; k < 4; ++k) p[k] = (unsigned char)(value >> (8 * k));
}

static void put64(unsigned char *p, uint64_t value)
{
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static uint64_t packed(unsigned int a, unsigned int b, unsigned int c)
{
    return (uint64_t)a | (uint64_t)b << 21 | (uint64_t)c << 42;
}

static void pack(unsigned char *file, const uint64_t *nodes)
{
    uint32_t sum = 0;
    memset(file, 0, FM_XLUT_HEADER_BYTES);
    memcpy(file, "XLUT", 4);
    file[4] = 1;
    file[6] = FM_XLUT_GRID;
    put32(file + 8, FM_XLUT_NODES);
    memcpy(file + 16, "TEST", 4);
    for (size_t i = 0; i < FM_XLUT_NODES; ++i) {
        put64(file + FM_XLUT_HEADER_BYTES + i * 8, nodes[i]);
        sum += (uint32_t)nodes[i] + (uint32_t)(nodes[i] >> 32);
    }
    put32(file + 12, sum);
}

/* Independent reference: direct position arithmetic, stable selection by
 * weight, separate channel sums, and signed floor division. No packed blend,
 * prepared axes, cached pair, or production luma/clamp helper is used. */
static int position(unsigned int value)
{
    return (int)((value * 4096u + 255u) / 510u);
}

static unsigned char output_byte(int numerator)
{
    int q = numerator / 2048;
    if (numerator < 0 && numerator % 2048) --q;
    q -= 128;
    return (unsigned char)(q < 0 ? 0 : q > 255 ? 255 : q);
}

static void reference(const uint64_t *nodes, unsigned char *quad)
{
    const unsigned int stride[3] = {289, 17, 1};
    const unsigned int mean = ((unsigned int)quad[0] + quad[1] + 1) / 2;
    unsigned int input[3] = {mean, quad[2], quad[3]}, weight[3], offset = 0;
    int used[3] = {0}, channel[4][3];
    unsigned int selected[3], corner[4];
    for (unsigned int a = 0; a < 3; ++a) {
        unsigned int p = (unsigned int)position(input[a]);
        unsigned int lower = p / 128;
        if (lower == 16) --lower;
        weight[a] = p - lower * 128;
        offset += lower * stride[a];
    }
    corner[0] = offset;
    for (unsigned int k = 0; k < 3; ++k) {
        unsigned int best = 3;
        for (unsigned int a = 0; a < 3; ++a)
            if (!used[a] && (best == 3 || weight[a] > weight[best])) best = a;
        used[best] = 1;
        selected[k] = best;
        corner[k + 1] = corner[k] + stride[best];
    }
    unsigned int barycentric[4] = {128 - weight[selected[0]],
        weight[selected[0]] - weight[selected[1]],
        weight[selected[1]] - weight[selected[2]], weight[selected[2]]};
    int sum[3] = {0}, slope = 0;
    for (unsigned int k = 0; k < 4; ++k)
        for (unsigned int a = 0; a < 3; ++a) {
            channel[k][a] = (int)((nodes[corner[k]] >> (21 * a)) & ((1u << 21) - 1));
            sum[a] += (int)barycentric[k] * channel[k][a];
        }
    for (unsigned int k = 0; k < 3; ++k)
        if (selected[k] == 0) slope = channel[k + 1][0] - channel[k][0];
    int p = position(mean);
    quad[0] = output_byte(sum[0] + slope * (position(quad[0]) - p) + 1024);
    quad[1] = output_byte(sum[0] + slope * (position(quad[1]) - p) + 1024);
    quad[2] = output_byte(sum[1] + 1024);
    quad[3] = output_byte(sum[2] + 1024);
}

static uint32_t next(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

static void patterned_nodes(uint64_t *nodes)
{
    for (unsigned int y = 0; y < 17; ++y)
        for (unsigned int cb = 0; cb < 17; ++cb)
            for (unsigned int cr = 0; cr < 17; ++cr)
                nodes[(y * 17 + cb) * 17 + cr] = packed(
                    (y * y * 29 + cb * 131 + cr * 23) % 8177,
                    (y * 179 + cb * cb * 17 + cr * 67) % 8177,
                    (y * 73 + cb * 41 + cr * cr * 31) % 8177);
}

static void bit_exact(struct FM_Xlut *context, uint64_t *nodes, unsigned char *file)
{
    patterned_nodes(nodes);
    pack(file, nodes);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
    /* Golden bytes from tools/lut/xlut.py camera_row at the pinned upstream
     * revision in README.md, with the patterned table above. */
    unsigned char golden[] = {0,0,0,0, 255,255,255,255, 0,255,128,128, 255,0,1,254,
        127,128,16,240, 0,255,255,0, 240,10,80,140, 32,222,222,32};
    const unsigned char expected[] = {0,0,0,0, 0,0,0,0, 0,255,64,54, 255,0,29,0,
        17,19,26,255, 0,255,234,0, 234,0,23,70, 0,255,176,0};
    assert(FM_Xlut_row(context, golden, sizeof golden) == FM_XLUT_OK);
    assert(memcmp(golden, expected, sizeof golden) == 0);

    uint32_t seed = 137;
    for (unsigned int table = 0; table < 4; ++table) {
        if (table) {
            for (size_t i = 0; i < FM_XLUT_NODES; ++i) {
                unsigned int a = next(&seed) % 8177, b = next(&seed) % 8177, c = next(&seed) % 8177;
                nodes[i] = packed(a, b, c);
            }
            /* Extreme lanes exercise saturation and negative luma slopes. */
            nodes[0] = packed(8176, 0, 8176);
            nodes[289] = packed(0, 8176, 0);
            pack(file, nodes);
            assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
        }
        for (unsigned int batch = 0; batch < 100; ++batch) {
            unsigned char storage[4 * 64 + 1], want[4 * 64];
            unsigned char *row = storage + 1;
            for (size_t k = 0; k < sizeof want; ++k) row[k] = (unsigned char)(next(&seed) >> 24);
            memcpy(row + 4, row, 4); /* repeated input hits the last-pair cache */
            memcpy(want, row, sizeof want);
            for (size_t k = 0; k < sizeof want; k += 4) reference(nodes, want + k);
            assert(FM_Xlut_row(context, row, sizeof want) == FM_XLUT_OK);
            assert(memcmp(row, want, sizeof want) == 0);
        }
    }
}

static void identity(struct FM_Xlut *context, uint64_t *nodes, unsigned char *file)
{
    for (unsigned int y = 0; y < 17; ++y)
        for (unsigned int cb = 0; cb < 17; ++cb)
            for (unsigned int cr = 0; cr < 17; ++cr)
                nodes[(y * 17 + cb) * 17 + cr] = packed(2048 + y * 255, 2048 + cb * 255, 2048 + cr * 255);
    pack(file, nodes);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
    /* Every luma pair, with all chroma codes across the rows. */
    for (unsigned int y0 = 0; y0 < 256; ++y0) {
        unsigned char row[1024], expected[1024];
        for (unsigned int y1 = 0; y1 < 256; ++y1) {
            row[y1 * 4] = (unsigned char)y0;
            row[y1 * 4 + 1] = (unsigned char)y1;
            row[y1 * 4 + 2] = (unsigned char)(y0 + y1);
            row[y1 * 4 + 3] = (unsigned char)(y0 - y1);
        }
        memcpy(expected, row, sizeof row);
        assert(FM_Xlut_row(context, row, sizeof row) == FM_XLUT_OK);
        assert(memcmp(row, expected, sizeof row) == 0);
    }
}

static void validation(struct FM_Xlut *context, uint64_t *nodes, unsigned char *file)
{
    patterned_nodes(nodes);
    pack(file, nodes);
    uint64_t first = nodes[0];
    assert(FM_Xlut_init(NULL, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_init(context, NULL, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES - 1, file, FM_XLUT_FILE_BYTES) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, NULL, FM_XLUT_FILE_BYTES) == FM_XLUT_ARGUMENT);
    for (size_t size = 0; size < FM_XLUT_FILE_BYTES; ++size) {
        assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, size) == FM_XLUT_SIZE);
        assert(context->nodes == NULL && nodes[0] == first);
    }
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES + 1) == FM_XLUT_SIZE);
    const unsigned int bad_header[] = {0, 4, 5, 6, 7, 8};
    for (size_t k = 0; k < sizeof bad_header / sizeof *bad_header; ++k) {
        file[bad_header[k]] ^= 1;
        assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_HEADER);
        file[bad_header[k]] ^= 1;
    }
    file[12] ^= 1;
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_CHECKSUM);
    assert(context->nodes == NULL && nodes[0] == first);
    file[12] ^= 1;
    for (unsigned int lane = 0; lane < 3; ++lane) {
        put64(file + 48, UINT64_C(8177) << (21 * lane));
        assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_NODE);
    }
    put64(file + 48, UINT64_C(1) << 63);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_NODE);
    pack(file, nodes);
    memset(file + 16, 'Z', 32);
    assert(FM_Xlut_init(context, nodes, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
    assert(strlen(context->title) == 32 && context->title[0] == 'Z');
}

static void bounds(struct FM_Xlut *context)
{
    unsigned char storage[51], before[51];
    for (size_t i = 0; i < sizeof storage; ++i) storage[i] = (unsigned char)(i * 29);
    memcpy(before, storage, sizeof storage);
    assert(FM_Xlut_rows(context, storage + 1, 50, 17, 16, 3) == FM_XLUT_OK);
    for (size_t y = 0; y < 3; ++y) {
        for (size_t k = 0; k < 16; k += 4) reference(context->nodes, before + 1 + y * 17 + k);
    }
    assert(memcmp(storage, before, sizeof storage) == 0);
    assert(FM_Xlut_row(context, NULL, 0) == FM_XLUT_OK);
    assert(FM_Xlut_rows(context, NULL, 0, 0, 0, 0) == FM_XLUT_OK);
    assert(FM_Xlut_row(context, NULL, 4) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_row(context, storage, 3) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, sizeof storage, 17, 16, 4) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, 49, 17, 16, 3) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, sizeof storage, 15, 16, 1) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, sizeof storage, 17, 15, 3) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, sizeof storage, 0, 0, 1) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, SIZE_MAX, SIZE_MAX, 4, SIZE_MAX) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, storage, 3, 4, 4, 1) == FM_XLUT_SIZE);
    assert(FM_Xlut_rows(context, NULL, 16, 16, 16, 1) == FM_XLUT_ARGUMENT);
    struct FM_Xlut invalid = {0};
    assert(FM_Xlut_row(&invalid, storage, 4) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_rows(&invalid, storage, sizeof storage, 17, 16, 3) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_row(NULL, storage, 4) == FM_XLUT_ARGUMENT);
    assert(memcmp(storage, before, sizeof storage) == 0);
}

int main(void)
{
    struct FM_Xlut context;
    uint64_t nodes[FM_XLUT_NODES];
    /* Byte view has a declared uint64_t type for safe payload reuse. */
    uint64_t words[(FM_XLUT_FILE_BYTES + 8) / 8];
    unsigned char *file = (unsigned char *)words;
    bit_exact(&context, nodes, file);
    identity(&context, nodes, file);
    validation(&context, nodes, file);
    bounds(&context);

    patterned_nodes(nodes);
    pack(file + 1, nodes);
    assert(FM_Xlut_init(&context, nodes, FM_XLUT_NODES, file + 1, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
    pack(file, nodes);
    assert(FM_Xlut_init(&context, words + 5, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_ARGUMENT);
    assert(FM_Xlut_init(&context, words + 6, FM_XLUT_NODES, file, FM_XLUT_FILE_BYTES) == FM_XLUT_OK);
    assert(context.nodes == words + 6 && memcmp(context.nodes, nodes, sizeof nodes) == 0);
    bounds(&context);
    puts("XLUT validation, upstream golden, scalar parity, identity, aliases, and row bounds pass");
    return 0;
}
