#include "include/x70_icons_cpu.h"
#include "include/x70_icon_raster.h"
#include "x70mod.h"

#if defined(XP4_TARGET)
#include <stddef.h>
extern void *malloc(size_t size);
extern void free(void *ptr);
#else
#include <stdlib.h>
#endif
#include <string.h>

#if defined(XP4_TARGET)
/* The raster (about 100 KB) is scratch only while an icon is drawn. Every scanline reads the icon's
 * points again, so it is a cached block of stock's heap, given back when x70_icons_ensure returns; the
 * uncached graphics pool (lib/memory/xp4/graphics) serves it while that heap has no room. */
#include "fm_graphics_pool.h"
#include "x70_lifetime.h"
#elif defined(XPP_TARGET)
#if defined(FM_XT20_BULK_REGION)
/* X-T20 2.11 declares a bulk region: the raster scratch is rewritten whole on
 * every icon (x70_icon_rasterize memsets it before the reads), so the
 * bulk-zero clear at settings start is the only initialization it needs. */
#define ICON_SCRATCH(name) X70_DATA_REGION_BULK(name)
#else
#define ICON_SCRATCH(name) X70_DATA_REGION_ZERO(name)
#endif
#else
#define ICON_SCRATCH(name)
#endif

#define ICON_SHADOW_KERNEL_SIZE 33u

static struct x70_vectors *active_vectors;
#if defined(XP4_TARGET)
struct icon_scratch {
    struct x70_icon_raster raster;
    unsigned char pixels[(X70_ICON_RASTER_MAX_SIZE + 2u) * (X70_ICON_RASTER_MAX_SIZE + 2u)];
};
static struct icon_scratch *icon_scratch, *icon_scratch_stock, *icon_scratch_pool;
static unsigned int icon_scratch_cell; /* the alpha bytes icon_scratch holds */
#define icon_raster (icon_scratch->raster)
#define icons_raster_pixels (icon_scratch->pixels)
/* Scratch for cells of `cell` alpha bytes. The block from stock's heap is only as large as the cells need: that heap
 * often had no room for one of the largest cell (91 KB), and icons drawn in the uncached pool are slow. */
static int icon_scratch_ready(unsigned int cell)
{
    if (cell > sizeof icon_scratch->pixels) return 0;
    if (icon_scratch && icon_scratch_cell >= cell) return 1;
    x70_free(icon_scratch_stock);
    icon_scratch_cell = cell;
    icon_scratch = icon_scratch_stock = x70_malloc_stock(__builtin_offsetof(struct icon_scratch, pixels) + cell);
    if (!icon_scratch) {
        if (!icon_scratch_pool) icon_scratch_pool = FM_graphics_pool_data(sizeof *icon_scratch_pool);
        icon_scratch = icon_scratch_pool;
        icon_scratch_cell = sizeof icon_scratch->pixels;
    }
    return icon_scratch != 0;
}
static void icon_scratch_done(void)
{
    x70_free(icon_scratch_stock);
    icon_scratch = icon_scratch_stock = 0;
}
#else
static struct x70_icon_raster icon_raster ICON_SCRATCH(icon_raster);
/* Global so that a mod can declare the stock GL texel copy that reads it as an
 * audit stock reader (glTexSubImage2D copies it synchronously). */
unsigned char icons_raster_pixels[(X70_ICON_RASTER_MAX_SIZE + 2u) *
    (X70_ICON_RASTER_MAX_SIZE + 2u)] ICON_SCRATCH(raster_pixels);
static int icon_scratch_ready(unsigned int cell) { (void)cell; return 1; }
static void icon_scratch_done(void) { }
#endif

static const struct x70_icon_definition *added;
static unsigned int added_count;

void x70_icons_add(const struct x70_icon_definition *definitions, unsigned int count)
{
    added = definitions;
    added_count = count;
}

static const struct x70_icon_definition *find_icon(unsigned int id)
{
    for (unsigned int i = 0; i < x70_icon_definition_count; ++i)
        if (x70_icon_definitions[i].id == id) return &x70_icon_definitions[i];
    for (unsigned int i = 0; i < added_count; ++i)
        if (added[i].id == id) return &added[i];
    return 0;
}

/* The alpha bytes of the largest cell, with its 1-pixel border, among the entries of `page`. */
static unsigned int largest_cell(const struct x70_vector *entries, unsigned int count, unsigned int page)
{
    unsigned int largest = 0;
    for (unsigned int i = 0; i < count; ++i) {
        const unsigned int cell = ((unsigned int)entries[i].w + 2u) * ((unsigned int)entries[i].h + 2u);
        if (entries[i].page == page && cell > largest) largest = cell;
    }
    return largest;
}

static int raster_icon(const struct x70_icon_definition *icon,
                       const struct x70_vector *entry, unsigned int outline,
                       unsigned char *pixels)
{
    return x70_icon_rasterize(&icon_raster, icon, entry->w, entry->h,
                              outline, pixels);
}

static unsigned int requested_icon(unsigned int id, unsigned int *outline)
{
    unsigned int source = x70_icons_outline_source(id);
    *outline = source ? x70_icons_outline_width(id) : 0;
    return x70_icons_turn_source(source ? source : id);
}

/* Turn a square icon cell in place. Its 1-pixel transparent border rotates
 * with the ink, so the atlas cell keeps the usual padding. */
static void turn_icon_pixels(unsigned char *pixels, unsigned int size,
                             unsigned int turns)
{
    unsigned int x, y;
    if (size < 2u || !turns) return;
    for (y = 0; y < size; ++y)
        for (x = y + 1u; x < size; ++x) {
            unsigned char swap = pixels[y * size + x];
            pixels[y * size + x] = pixels[x * size + y];
            pixels[x * size + y] = swap;
        }
    if (turns == 1u) {
        for (y = 0; y < size; ++y)
            for (x = 0; x < size / 2u; ++x) {
                unsigned char swap = pixels[y * size + x];
                pixels[y * size + x] = pixels[y * size + size - 1u - x];
                pixels[y * size + size - 1u - x] = swap;
            }
    } else if (turns == 3u) {
        for (x = 0; x < size; ++x)
            for (y = 0; y < size / 2u; ++y) {
                unsigned char swap = pixels[y * size + x];
                pixels[y * size + x] = pixels[(size - 1u - y) * size + x];
                pixels[(size - 1u - y) * size + x] = swap;
            }
    } else {
        for (x = 0; x < size * size / 2u; ++x) {
            unsigned char swap = pixels[x];
            pixels[x] = pixels[size * size - 1u - x];
            pixels[size * size - 1u - x] = swap;
        }
    }
}

static int icon_measure(unsigned int id, unsigned int height,
                        unsigned int *width_out)
{
    unsigned int outline = 0;
    if (!width_out || !height || height > X70_ICON_RASTER_MAX_SIZE ||
        !find_icon(requested_icon(id, &outline))) return -1;
    *width_out = height;
    return 0;
}

static int draw_icons(const struct x70_vector *entries, unsigned int count,
                      unsigned int page)
{
    if (!active_vectors || !entries || !icon_scratch_ready(largest_cell(entries, count, page))) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        unsigned int outline = 0;
        const struct x70_icon_definition *icon;
        unsigned int width, height;
        if (entry->page != page) continue;
        icon = find_icon(requested_icon(entry->id, &outline));
        if (!icon) return -1;
        width = (unsigned int)entry->w + 2u;
        height = (unsigned int)entry->h + 2u;
        if (width > X70_ICON_RASTER_MAX_SIZE + 2u ||
            height > X70_ICON_RASTER_MAX_SIZE + 2u ||
            raster_icon(icon, entry, outline, icons_raster_pixels)) return -1;
        if (x70_icons_turns(entry->id)) {
            if (width != height) return -1;
            turn_icon_pixels(icons_raster_pixels, width,
                             x70_icons_turns(entry->id));
        }
        if (x70_icons_atlas_upload(active_vectors, entry, icons_raster_pixels,
                                   width, height)) return -1;
    }
    return 0;
}

struct icon_shadow_source {
    const unsigned char *pixels;
    unsigned int width, height;
};

static int icon_shadow_read_alpha(void *opaque, unsigned int row,
                                  unsigned char *alpha)
{
    const struct icon_shadow_source *source = opaque;
    if (!source || row >= source->height || !alpha) return -1;
    for (unsigned int x = 0; x < source->width; ++x)
        alpha[x] = source->pixels[(row + 1u) * (source->width + 2u) + x + 1u];
    return 0;
}

static float exp_negative(float value)
{
    if (value >= 16.0f) return 0.0f;
    float reduced = value * (1.0f / 16.0f);
    float term = 1.0f, result = 1.0f;
    for (unsigned int i = 1; i <= 14u; ++i) {
        term *= -reduced / (float)i;
        result += term;
    }
    for (unsigned int i = 0; i < 4u; ++i) result *= result;
    return result > 0.0f ? result : 0.0f;
}

static int render_shadow_rows(struct x70_vectors *vectors,
                              const struct x70_vector *entry,
                              unsigned int source_width,
                              unsigned int source_height, float radius,
                              int (*read_alpha)(void *, unsigned int,
                                                unsigned char *),
                              void *context)
{
    float weights[ICON_SHADOW_KERNEL_SIZE];
    unsigned int pad, ring_rows, next_source = 0;
    float sigma, total = 0.0f;
    unsigned char *ring, *alpha;
    if (!vectors || !entry || !read_alpha || !(radius > 0.0f) ||
        !entry->w || !entry->h) return -1;
    pad = (x70_vectors_shadow_padding(entry->id) + 1u) / 2u;
    if (!pad || pad > (ICON_SHADOW_KERNEL_SIZE - 1u) / 2u ||
        entry->w <= 2u * pad || entry->h <= 2u * pad ||
        source_width != entry->w - 2u * pad ||
        source_height != entry->h - 2u * pad) return -1;
    ring_rows = 2u * pad + 1u;
    ring = malloc(ring_rows * (unsigned int)entry->w);
    alpha = malloc((unsigned int)entry->w + 2u);
    if (!ring || !alpha) {
        free(ring);
        free(alpha);
        return -1;
    }
    sigma = radius * 0.5f;
    for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
        float normalized = (float)offset / sigma;
        float weight = exp_negative(0.5f * normalized * normalized);
        weights[offset + (int)pad] = weight;
        total += weight;
    }
    if (!(total > 0.0f)) {
        free(ring);
        free(alpha);
        return -1;
    }
    for (unsigned int i = 0; i < ring_rows; ++i) weights[i] /= total;

    for (unsigned int row = 0; row < (unsigned int)entry->h + 2u; ++row) {
        memset(alpha, 0, (unsigned int)entry->w + 2u);
        if (row && row <= entry->h) {
            unsigned int output_y = row - 1u;
            unsigned int last_source = output_y + pad;
            if (last_source >= entry->h) last_source = entry->h - 1u;
            while (next_source <= last_source) {
                unsigned char *horizontal = ring +
                    (next_source % ring_rows) * (unsigned int)entry->w;
                memset(horizontal, 0, entry->w);
                if (next_source >= pad) {
                    unsigned int source_y = next_source - pad;
                    if (source_y < source_height) {
                        if (read_alpha(context, source_y, alpha + 1u)) {
                            free(ring);
                            free(alpha);
                            return -1;
                        }
                        for (unsigned int x = 0; x < entry->w; ++x) {
                            float coverage = 0.0f;
                            for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
                                int source_x = (int)x - offset - (int)pad;
                                if (source_x >= 0 && source_x < (int)source_width)
                                    coverage += alpha[source_x + 1] *
                                        weights[offset + (int)pad];
                            }
                            horizontal[x] = (unsigned char)(coverage > 255.0f ? 255.0f :
                                coverage + 0.5f);
                        }
                    }
                }
                ++next_source;
            }
            memset(alpha, 0, (unsigned int)entry->w + 2u);
            for (unsigned int x = 0; x < entry->w; ++x) {
                float coverage = 0.0f;
                for (int offset = -(int)pad; offset <= (int)pad; ++offset) {
                    int source_y = (int)output_y - offset;
                    if (source_y >= 0 && source_y < (int)entry->h)
                        coverage += ring[((unsigned int)source_y % ring_rows) *
                            (unsigned int)entry->w + x] *
                            weights[offset + (int)pad];
                }
                alpha[x + 1u] = (unsigned char)(coverage > 255.0f ? 255.0f :
                    coverage + 0.5f);
            }
        }
        if (x70_icons_atlas_upload_row(vectors, entry, alpha,
                                       (unsigned int)entry->w + 2u, row)) {
            free(ring);
            free(alpha);
            return -1;
        }
    }
    free(ring);
    free(alpha);
    return 0;
}

static int draw_shadow_icons(const struct x70_vector *entries,
                             unsigned int count, unsigned int page)
{
    if (!active_vectors || !entries || !icon_scratch_ready(largest_cell(entries, count, page))) return -1;
    for (unsigned int i = 0; i < count; ++i) {
        const struct x70_vector *entry = &entries[i];
        unsigned int source_id, pad, icon_id, width, height;
        struct x70_vector source = {0};
        const struct x70_icon_definition *icon;
        struct icon_shadow_source pixels;
        if (entry->page != page) continue;
        source_id = x70_vectors_shadow_source(entry->id);
        pad = (x70_vectors_shadow_padding(entry->id) + 1u) / 2u;
        if (!source_id || !pad || entry->w <= 2u * pad ||
            entry->h <= 2u * pad) return -1;
        icon_id = x70_icons_outline_source(source_id);
        if (!icon_id) icon_id = source_id;
        icon = find_icon(icon_id);
        width = (unsigned int)entry->w - 2u * pad;
        height = (unsigned int)entry->h - 2u * pad;
        if (!icon || width > X70_ICON_RASTER_MAX_SIZE ||
            height > X70_ICON_RASTER_MAX_SIZE) return -1;
        source.id = source_id;
        source.w = (unsigned short)width;
        source.h = (unsigned short)height;
        if (raster_icon(icon, &source,
                        x70_icons_outline_width(source_id),
                        icons_raster_pixels)) return -1;
        pixels = (struct icon_shadow_source){icons_raster_pixels, width, height};
        if (render_shadow_rows(active_vectors, entry, width, height,
                               x70_vectors_shadow_radius(entry->id),
                               icon_shadow_read_alpha, &pixels)) return -1;
    }
    return 0;
}

int x70_icons_ensure(struct x70_vectors *vectors, const unsigned int *ids,
                     unsigned int count, unsigned int height)
{
    int result;
    unsigned int shadows;
    if (!vectors || (count && !ids) || active_vectors) return -1;
    shadows = count && x70_vectors_shadow_source(ids[0]);
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int outline = 0;
        unsigned int source = x70_vectors_shadow_source(ids[i]);
        if (!!source != !!shadows ||
            !find_icon(requested_icon(source ? source : ids[i], &outline)))
            return -1;
    }
    active_vectors = vectors;
    if (shadows)
        result = x70_vectors_ensure_shadow_with(vectors, ids, count, height,
                                                icon_measure, draw_shadow_icons);
    else
        result = x70_vectors_ensure_with(vectors, ids, count, height,
                                         icon_measure, draw_icons);
    icon_scratch_done();
    active_vectors = 0;
    return result;
}
