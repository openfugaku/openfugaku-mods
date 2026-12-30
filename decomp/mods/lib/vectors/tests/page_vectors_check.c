/* A page with several new colored values prepares at most one cell per
 * submit; the rest stay missing and the renderer's next refresh does one
 * more. Bounds the raster work a frame can add. Without that bound, the
 * missing cells are rasterized in batches, not one ensure call each. */
#include "focal_page_vectors.h"
#include "x70_icons.h"
#include <stdio.h>
#include <string.h>

static unsigned int ensured, ensure_calls;

static int colored(unsigned int id, unsigned int paint_set)
{ (void)paint_set; return id != 0xff000099u; }
static int measure(unsigned int id, unsigned int height, unsigned int *width)
{ (void)id; *width = height; return 0; }
static int draw(const struct x70_vector *entries, unsigned int count, unsigned int page)
{ (void)entries; (void)count; (void)page; return 0; }
static int ensure(struct x70_vectors *vectors, const struct Focal_VectorAsset *assets,
                  unsigned int count, unsigned int height)
{
    unsigned int ids[8], i;
    if (count > 8) return -1;
    for (i = 0; i < count; ++i) ids[i] = assets[i].id;
    ensured += count;
    ++ensure_calls;
    return x70_vectors_ensure_with(vectors, ids, count, height, measure, draw);
}

int x70_vectors_render_with(struct x70_vectors *vectors, const struct x70_vector *entries,
                            unsigned int count, x70_vectors_draw_fn fn)
{ (void)vectors; (void)entries; (void)count; (void)fn; return 0; }
void x70_vectors_render_destroy(struct x70_vectors *vectors) { (void)vectors; }
int x70_vectors_stock_draw(const struct x70_vector *entries, unsigned int count, unsigned int page)
{ (void)entries; (void)count; (void)page; return 0; }
unsigned int x70_icons_outline_source(unsigned int id) { (void)id; return 0; }

int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width)
{ (void)id; if (!width || !height) return -1; *width = height; return 0; }
int x70_vectors_ink_bounds(unsigned int id, unsigned int height, unsigned int canvas_width,
                           unsigned int canvas_height, unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{ (void)id; (void)height; (void)canvas_width; (void)canvas_height; (void)left; (void)top;
  (void)right; (void)bottom; return -1; }
int x70_vectors_render_shadow_with(struct x70_vectors *vectors,
                                   const struct x70_vector *entries, unsigned int count,
                                   x70_vectors_draw_fn fn)
{ (void)vectors; (void)entries; (void)count; (void)fn; return 0; }

static const struct Focal_Artwork artwork = {ensure, colored, 2u * 1024u * 1024u, 1u};

int main(void)
{
    struct Focal_PageVectors page = {0};
    struct Focal_VectorDescriptors descriptors = {0};
    unsigned int ids[3] = {0xff000001u, 0xff000002u, 0xff000003u};
    unsigned int i;
    for (i = 0; i < 3; ++i)
        descriptors.visible.items[descriptors.visible.count++] =
            (struct Focal_VectorAsset){ids[i], 30, 0, 0};
    for (i = 0; i < 3; ++i) {
        if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 0)) {
            fprintf(stderr, "prepare failed at %u\n", i);
            return 1;
        }
        if (ensured != i + 1) {
            fprintf(stderr, "prepared %u cells after %u submits (want %u)\n",
                    ensured, i + 1, i + 1);
            return 1;
        }
        if (page.cache.count != i + 1) {
            fprintf(stderr, "cache holds %u cells after %u submits\n",
                    page.cache.count, i + 1);
            return 1;
        }
    }
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 0) || ensured != 3) {
        fprintf(stderr, "cached page prepared again (%u)\n", ensured);
        return 1;
    }
    /* 2 MiB of 256-texel RGBA8 pages: eight, one held back. */
    if (page.cache.page_size != X70_VECTORS_PAGE || page.cache.page_limit != 7) {
        fprintf(stderr, "page cache %u/%u\n", page.cache.page_size, page.cache.page_limit);
        return 1;
    }
    /* A menu without artwork over the shooting layer: the kept page draws
     * nothing again, and a frame that does not keep it frees it. */
    descriptors.visible.count = 0;
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 1) || page.cache.count != 3) return 1;
    descriptors.visible.count = 3;
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 1) || ensured != 3) {
        fprintf(stderr, "kept page drawn again (%u)\n", ensured);
        return 1;
    }
    descriptors.visible.count = 0;
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 0) || page.cache.page_size) return 1;
    descriptors.visible.count = 1;
    descriptors.visible.items[0] = (struct Focal_VectorAsset){0xff000085u, 300, 0, 0};
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, 0, 0) ||
        page.cache.page_size != X70_VECTORS_ARTWORK_PAGE || !page.cache.count) {
        fprintf(stderr, "300-pixel colored asset did not fit its page\n");
        return 1;
    }
    Focal_PageVectors_close(&page);
    struct x70_vectors icons;
    x70_vectors_init(&icons, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_ALPHA8);
    x70_vectors_frame(&icons);
    descriptors.visible.items[0] = (struct Focal_VectorAsset){0xff000099u, 30, 0, 0};
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, &icons, 0) ||
        page.cache.page_size) {
        fprintf(stderr, "an unpinned native atlas should receive the icon\n");
        return 1;
    }
    for (i = 0; i < icons.page_limit; ++i) icons.page_used[i] = icons.frame;
    if (Focal_PageVectors_prepare(&page, &artwork, &descriptors, &icons, 0) ||
        page.cache.page_size != X70_VECTORS_PAGE ||
        !x70_vectors_find(&page.cache, 0xff000099u, 30)) {
        fprintf(stderr, "a pinned native atlas should spill the icon to the page atlas\n");
        return 1;
    }
    Focal_PageVectors_close(&page);

    /* A full entry table whose only page holds a visible cell: the new cell
     * repacks the visible ones instead of failing the frame (P0-5b). */
    static const struct Focal_Artwork unbounded = {ensure, colored, 2u * 1024u * 1024u, 0u};
    /* The first frame's twenty new icons: three batches of eight. */
    descriptors.visible.count = 0;
    for (i = 0; i < 20; ++i)
        descriptors.visible.items[descriptors.visible.count++] =
            (struct Focal_VectorAsset){0xff000300u + i, 30, 0, 0};
    ensure_calls = 0;
    if (Focal_PageVectors_prepare(&page, &unbounded, &descriptors, 0, 0) ||
        page.cache.count != 20 || ensure_calls != 3) {
        fprintf(stderr, "twenty new icons: %u cells in %u ensure calls (want 20 in 3)\n",
                page.cache.count, ensure_calls);
        return 1;
    }
    Focal_PageVectors_close(&page);

    descriptors.visible.count = 0;
    for (i = 0; i < X70_VECTORS_MAX; ++i)
        descriptors.visible.items[descriptors.visible.count++] =
            (struct Focal_VectorAsset){0xff000100u + i, 30, 0, 0};
    if (Focal_PageVectors_prepare(&page, &unbounded, &descriptors, 0, 0) ||
        page.cache.count != X70_VECTORS_MAX) {
        fprintf(stderr, "filling the table: %u cells\n", page.cache.count);
        return 1;
    }
    descriptors.visible.count = 2;
    descriptors.visible.items[0] = (struct Focal_VectorAsset){0xff000100u, 30, 0, 0};
    descriptors.visible.items[1] = (struct Focal_VectorAsset){0xff000200u, 30, 0, 0};
    if (Focal_PageVectors_prepare(&page, &unbounded, &descriptors, 0, 0) ||
        !x70_vectors_find(&page.cache, 0xff000100u, 30) ||
        !x70_vectors_find(&page.cache, 0xff000200u, 30) || page.cache.count != 2) {
        fprintf(stderr, "a full table with a visible cell on every page did not repack (%u)\n",
                page.cache.count);
        return 1;
    }
    Focal_PageVectors_close(&page);
    return 0;
}
