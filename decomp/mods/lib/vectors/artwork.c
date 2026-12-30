/* Portable reader for solid-paint GVFF artwork. The source remains resident;
 * callers supply a bounded working copy for palette changes. */
#include "include/x70_vectors.h"
#include <stdint.h>
#include <string.h>

enum {
    GVFF_MAGIC = 0x46465647u,
    GVFF_SOLID_PAINT = 0x1b00u,
    GVFF_FLOAT_ONE = 0x3f800000u,
    GVFF_HEADER_BYTES = 56,
    GVFF_PAINT_BYTES = 36,
    GVFF_PATH_BYTES = 52
};

struct artwork {
    unsigned int path_count;
    unsigned int paint_count;
    uint32_t *paints;
    uint32_t *first_path;
};

static int copy_artwork(const void *resource, void *scratch,
                        unsigned int capacity, struct artwork *art)
{
    const uint32_t *header = resource;
    unsigned int bytes, paths_offset, i;

    if (!resource || !scratch || capacity < GVFF_HEADER_BYTES ||
        header[0] != GVFF_MAGIC || header[7] || !header[6] ||
        header[6] > (capacity - GVFF_HEADER_BYTES) / GVFF_PAINT_BYTES) {
        return -1;
    }
    bytes = GVFF_HEADER_BYTES + header[6] * GVFF_PAINT_BYTES;
    paths_offset = bytes;
    for (i = 0; i < header[6]; ++i) {
        const uint32_t *paint = (const void *)((const unsigned char *)resource +
            GVFF_HEADER_BYTES + i * GVFF_PAINT_BYTES);
        if (paint[1] != GVFF_SOLID_PAINT || paint[5] != GVFF_FLOAT_ONE) {
            return -1;
        }
    }
    for (i = 0; i < header[5]; ++i) {
        const uint32_t *path;
        unsigned int segments;

        if (GVFF_PATH_BYTES > capacity - bytes) {
            return -1;
        }
        path = (const void *)((const unsigned char *)resource + bytes);
        bytes += GVFF_PATH_BYTES;
        if ((path[0] & ~3u) ||
            ((path[0] & 1u) && path[3] >= header[6]) ||
            ((path[0] & 2u) && path[4] >= header[6]) ||
            path[11] > capacity - bytes) {
            return -1;
        }
        /* Stock consumes a padding word even for aligned segment counts. */
        segments = (path[11] & ~3u);
        if (capacity - bytes - segments < 4u) {
            return -1;
        }
        bytes += segments + 4u;
        if (path[12] > capacity - bytes) {
            return -1;
        }
        bytes += path[12];
    }
    memcpy(scratch, resource, bytes);
    art->path_count = header[5];
    art->paint_count = header[6];
    art->paints = (void *)((unsigned char *)scratch + GVFF_HEADER_BYTES);
    art->first_path = (void *)((unsigned char *)scratch + paths_offset);
    return 0;
}

int x70_vectors_prepare_key(const void *resource, void *scratch,
                             unsigned int capacity, const void **prepared)
{
    struct artwork art;
    unsigned int i;

    if (!prepared || copy_artwork(resource, scratch, capacity, &art) ||
        art.paint_count != 3 || art.path_count > 32) {
        return -1;
    }
    for (i = 0; i < art.paint_count; ++i) {
        float *color = (void *)(art.paints + i * (GVFF_PAINT_BYTES / 4) + 2);
        float value = 299.0f * color[0] + 587.0f * color[1] +
            114.0f * color[2] < 500.0f ? 1.0f : 0.0f;
        color[0] = color[1] = color[2] = value;
    }
    *prepared = scratch;
    return 0;
}

/* Stock's menu palette: every paint white, so the caller's tint colours the
 * icon, and pure red, the exporter's outline stroke, transparent, so the
 * drawn icon is its fill alone. */
static void white_ink(struct artwork *art)
{
    unsigned int i;

    for (i = 0; i < art->paint_count; ++i) {
        uint32_t *paint = art->paints + i * (GVFF_PAINT_BYTES / 4);
        if (paint[2] == GVFF_FLOAT_ONE && !paint[3] && !paint[4]) paint[5] = 0;
        paint[2] = paint[3] = paint[4] = GVFF_FLOAT_ONE;
    }
}

int x70_vectors_prepare_mask(const void *resource, void *scratch,
                              unsigned int capacity, const void **prepared)
{
    struct artwork art;

    if (!prepared || copy_artwork(resource, scratch, capacity, &art) ||
        art.path_count < 2 || art.first_path[0] != 2 ||
        art.first_path[11] != 5 || art.first_path[12] != 32) {
        return -1;
    }
    art.first_path[0] = 0;
    white_ink(&art);
    *prepared = scratch;
    return 0;
}

/* Artwork whose first path is not the bounds plate: the stock-plate template
 * draws its pictogram as the hole of one even-odd plate path, so the drawn
 * area is the icon itself. Every path stays and the palette whitens its ink. */
int x70_vectors_prepare_ink(const void *resource, void *scratch,
                             unsigned int capacity, const void **prepared)
{
    struct artwork art;

    if (!prepared || copy_artwork(resource, scratch, capacity, &art)) return -1;
    white_ink(&art);
    *prepared = scratch;
    return 0;
}

/* The authored placeholder a template paint names, or -1 for any other
 * color. Stock exports its three paints as exact black, white and red. */
static int placeholder_paint(const uint32_t *paint)
{
    uint32_t red = paint[2], green = paint[3], blue = paint[4];
    if (!red && !green && !blue) return 0;
    if (red == GVFF_FLOAT_ONE && green == GVFF_FLOAT_ONE &&
        blue == GVFF_FLOAT_ONE) return 1;
    if (red == GVFF_FLOAT_ONE && !green && !blue) return 2;
    return -1;
}

int x70_vectors_prepare_paints(const void *resource, void *scratch,
                                unsigned int capacity, const void **prepared,
                                const struct x70_vector_paints *paints)
{
    struct artwork art;
    unsigned int i;

    if (!prepared || !paints || copy_artwork(resource, scratch, capacity, &art) ||
        !art.paint_count) return -1;
    for (i = 0; i < art.paint_count; ++i) {
        uint32_t *paint = art.paints + i * (GVFF_PAINT_BYTES / 4);
        const struct x70_vector_color *color;
        float *value = (void *)(paint + 2);
        int slot = placeholder_paint(paint);
        static const float scale = 1.0f / 255.0f;
        /* A template may use a subset of the three placeholders, or repeat
         * them; a paint with any other color is authored artwork. */
        if (slot < 0) continue;
        color = slot == 0 ? &paints->black : slot == 1 ? &paints->white : &paints->red;
        value[0] = (float)color->r * scale;
        value[1] = (float)color->g * scale;
        value[2] = (float)color->b * scale;
        value[3] = (float)color->a * scale;
    }
    *prepared = scratch;
    return 0;
}

void x70_vectors_paint_mapping(const struct x70_vector_paints *paints,
                               float out[24])
{
    static const float placeholders[3][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        {1.0f, 0.0f, 0.0f, 1.0f},
    };
    const struct x70_vector_color *colors[3] = {
        &paints->black, &paints->white, &paints->red};
    unsigned int i;

    for (i = 0; i < 3; ++i) {
        out[i * 8 + 0] = placeholders[i][0];
        out[i * 8 + 1] = placeholders[i][1];
        out[i * 8 + 2] = placeholders[i][2];
        out[i * 8 + 3] = placeholders[i][3];
        out[i * 8 + 4] = (float)colors[i]->r / 255.0f;
        out[i * 8 + 5] = (float)colors[i]->g / 255.0f;
        out[i * 8 + 6] = (float)colors[i]->b / 255.0f;
        out[i * 8 + 7] = (float)colors[i]->a / 255.0f;
    }
}
