/* The atlas state and its lookups: what a renderer needs to find a cell,
 * with no rasterizer behind it. vectors.c fills the pages. */
#include "include/x70_vectors.h"
#include "x70mod.h"
#include <string.h>

/* Layout registers a place's colors; the draw task reads them. Publish the
 * colors before their count, as the shadow IDs do. */
#ifdef __arm__
#define VECTOR_CACHE_SHARED X70_SHARED
#else
#define VECTOR_CACHE_SHARED
#endif

static VECTOR_CACHE_SHARED struct x70_vector_paints paint_sets[X70_VECTORS_PAINT_SET_MAX];
static VECTOR_CACHE_SHARED unsigned int paint_set_count;

int x70_vectors_paint_set(const struct x70_vector_paints *paints)
{
    return x70_vectors_paint_set_within(paints, X70_VECTORS_PAINT_SET_MAX);
}

int x70_vectors_paint_set_within(const struct x70_vector_paints *paints, unsigned int limit)
{
    unsigned int i;
    if (!paints) return 0;
    for (i = 0; i < paint_set_count; ++i)
        if (!memcmp(&paint_sets[i], paints, sizeof *paints)) return (int)i + 1;
    if (paint_set_count >= limit || paint_set_count == X70_VECTORS_PAINT_SET_MAX) return -1;
    paint_sets[paint_set_count] = *paints;
    __sync_synchronize();
    ++paint_set_count;
    return (int)paint_set_count;
}

const struct x70_vector_paints *x70_vectors_paint_set_colors(unsigned int set)
{
    return set && set <= paint_set_count ? &paint_sets[set - 1] : 0;
}

/* Changed by the task that selects artwork data, read by the drawing task. */
static VECTOR_CACHE_SHARED unsigned int artwork_revision;

void FM_Vectors_artworkChanged(void)
{
    __sync_synchronize();
    ++artwork_revision;
}

unsigned int FM_Vectors_artworkRevision(void) { return artwork_revision; }

/* Shared by every cache, so a cache initialized again never repeats a
 * generation it had before. */
static unsigned int generations;

void x70_vectors_changed(struct x70_vectors *v)
{
    if (!++generations) ++generations;
    v->generation = generations;
}

void x70_vectors_init(struct x70_vectors *v, unsigned int page_size,
                       enum x70_vectors_format format)
{
    unsigned int i;
    if (!v) return;
    for (i = 0; i < X70_VECTORS_MAX; ++i)
        v->entries[i] = (struct x70_vector){0};
    v->count = 0;
    v->shelf_x = 0;
    v->shelf_y = 0;
    v->shelf_height = 0;
    v->page = 0;
    for (i = 0; i < X70_VECTORS_PAGES; ++i) v->textures[i] = 0;
    v->surface = 0;
    v->format = format;
    v->rows_bottom_up = 0;
    v->page_limit = X70_VECTORS_PAGES;
    for (i = 0; i < X70_VECTORS_PAGES; ++i) v->page_used[i] = 0;
    v->frame = 0;
    v->evictions = 0;
    v->artwork_revision = artwork_revision;
    v->page_size = page_size == X70_VECTORS_ARTWORK_PAGE ? X70_VECTORS_ARTWORK_PAGE :
        page_size == X70_VECTORS_NATIVE_PAGE ?
        X70_VECTORS_NATIVE_PAGE : X70_VECTORS_PAGE;
    x70_vectors_changed(v);
}

void x70_vectors_reset(struct x70_vectors *v)
{
    unsigned int i;
    v->count = v->shelf_x = v->shelf_y = v->shelf_height = v->page = 0;
    for (i = 0; i < X70_VECTORS_PAGES; ++i) v->page_used[i] = 0;
    v->frame = v->evictions = 0;
    v->artwork_revision = artwork_revision;
    x70_vectors_changed(v);
}

int x70_vectors_set_page_limit(struct x70_vectors *v, unsigned int pages)
{
    if (!v || !pages || pages > X70_VECTORS_PAGES || v->count || v->surface) return -1;
    v->page_limit = pages;
    x70_vectors_changed(v);
    return 0;
}

void x70_vectors_frame(struct x70_vectors *v)
{
    if (!v) return;
    if (v->artwork_revision != artwork_revision) x70_vectors_reset(v);
    ++v->frame;
}

void x70_vectors_mark_used(struct x70_vectors *v, const struct x70_vector *entry)
{
    if (v && entry) v->page_used[entry->page] = v->frame;
}

static int same_width(unsigned int entry, unsigned int width)
{
    return !entry || !width || entry == width;
}

const struct x70_vector *x70_vectors_find_painted(const struct x70_vectors *v,
                                                   unsigned int id,
                                                   unsigned int height,
                                                   unsigned int width,
                                                   unsigned int paint_set)
{
    unsigned int i;
    if (!v) return 0;
    for (i = 0; i < v->count; ++i)
        if (v->entries[i].id == id && v->entries[i].height == height &&
            same_width(v->entries[i].width, width) &&
            v->entries[i].paint_set == paint_set)
            return &v->entries[i];
    return 0;
}

const struct x70_vector *x70_vectors_find(const struct x70_vectors *v,
                                          unsigned int id,
                                          unsigned int height)
{
    return x70_vectors_find_painted(v, id, height, 0, 0);
}
