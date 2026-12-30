#include "focal_page_vectors.h"
#include "focal_layer_tree.h"
#include "x70_icons.h"
#include <string.h>

static unsigned int fitting_page(unsigned int width, unsigned int height)
{
    unsigned int page = X70_VECTORS_NATIVE_PAGE;
    while (page < width + 2u || page < height + 2u) page *= 2u;
    return page <= X70_VECTORS_ARTWORK_PAGE ? page : 0;
}

unsigned int Focal_vectorPageSize(const struct Focal_Artwork *artwork,
                                  const struct Focal_VectorAsset *asset)
{
    unsigned int id = asset->id, height = asset->size, requested_width = asset->width;
    const int colored = artwork->colored(id, asset->paint_set);
    unsigned int width, source = x70_vectors_shadow_source(id);
    unsigned int pad = x70_vectors_shadow_padding(id);
    if (source && height <= 2u * pad) return 0;
    if ((source ? source : id) >> 24 == 0xfeu ||
        x70_icons_turns(source ? source : id) ||
        x70_icons_outline_source(source ? source : id)) width = height;
    else {
        /* Measuring also refuses bitmap kinds no page can draw; colored
         * artwork without a measurable record keeps the RGBA artwork page. */
        if (x70_vectors_measure(source ? source : id, height - 2u * pad, &width))
            return colored ? X70_VECTORS_PAGE : 0;
        width = !source && requested_width ? requested_width : width + 2u * pad;
    }
    const unsigned int page = fitting_page(source ? (width + 1u) / 2u : width,
                                          source ? (height + 1u) / 2u : height);
    /* Colored artwork needs RGBA storage. Give large stock artwork the page
     * it needs while keeping small colored cells out of the alpha atlas. */
    return page == X70_VECTORS_NATIVE_PAGE && colored ? X70_VECTORS_PAGE : page;
}

void Focal_PageVectors_close(struct Focal_PageVectors *page)
{
    if (page->cache.page_size) x70_vectors_destroy(&page->cache);
    memset(page, 0, sizeof *page);
}

static int same_asset(const struct Focal_VectorAsset *a, unsigned int id, unsigned int height,
                      unsigned int width, unsigned int paint_set)
{
    return a->id == id && a->size == height && a->width == width && a->paint_set == paint_set;
}

void Focal_vectorListBegin(struct Focal_VectorList *assets)
{
    assets->previous = assets->count;
    assets->count = 0;
    assets->changed = 0;
}

int Focal_vectorListAdd(struct Focal_VectorList *assets, unsigned int id, unsigned int height,
                        unsigned int width, unsigned int paint_set)
{
    for (unsigned int i = 0; i < assets->count; ++i)
        if (same_asset(&assets->items[i], id, height, width, paint_set)) return 0;
    if (assets->count == 2u * X70_VECTORS_MAX) return -1;
    /* Entries past count still hold the last listing. */
    if (assets->count >= assets->previous ||
        !same_asset(&assets->items[assets->count], id, height, width, paint_set))
        assets->changed = 1;
    assets->items[assets->count++] =
        (struct Focal_VectorAsset){id, height, (unsigned char)paint_set, (unsigned short)width};
    return 0;
}

int Focal_vectorListChanged(const struct Focal_VectorList *assets)
{
    return assets->changed || assets->count != assets->previous;
}

int Focal_collectRetainedVectors(struct Focal_VectorList *retained,
                          const struct Focal_LayerTree *tree, float scale_x, float scale_y)
{
    if (retained->tree == tree && tree->content_generation &&
        retained->generation == tree->content_generation)
        return 0;
    retained->generation = 0;
    Focal_vectorListBegin(retained);
    for (unsigned int i = 0; i < tree->count; ++i) {
        const struct Focal_Layer *layer = &tree->layers[i];
        if (!layer->model.id) continue;
        for (unsigned int j = 0; j < layer->model.content.count; ++j) {
            const struct Focal_DLItem *item = &tree->arena->items[layer->model.content.first + j];
            if (FOCAL_DL_OP(item) != FOCAL_DL_IMAGE || !item->arg || item->h <= 0) continue;
            const unsigned int height = Focal_DL_imagePixels(item->h, scale_y);
            const unsigned int width = Focal_DL_imagePixels(item->w, scale_x);
            if (Focal_vectorListAdd(retained, item->arg, height, width, item->a)) return -1;
        }
    }
    retained->tree = tree;
    retained->generation = tree->content_generation;
    return 1;
}

static int listed(const struct Focal_VectorList *list, struct Focal_VectorAsset asset)
{
    for (unsigned int i = 0; list && i < list->count; ++i)
        if (list->items[i].id == asset.id && list->items[i].size == asset.size &&
            list->items[i].width == asset.width &&
            list->items[i].paint_set == asset.paint_set) return 1;
    return 0;
}

/* Add the resident icons of `list`, except those in `skip`, to `wanted`:
 * present ones always (they stay in the working set), missing ones within
 * the budget. */
static int want_icons(struct x70_vectors *cache, const struct Focal_Artwork *artwork,
                      const struct Focal_VectorList *list,
                      const struct Focal_VectorList *skip,
                      struct Focal_LayoutAssets *wanted, unsigned int *budget,
                      unsigned int *missing)
{
    for (unsigned int i = 0; i < list->count; ++i) {
        struct Focal_VectorAsset asset = list->items[i];
        if (listed(skip, asset)) continue;
        const struct x70_vector *entry = x70_vectors_find_painted(cache, asset.id, asset.size,
                                                                 asset.width, asset.paint_set);
        unsigned int required = entry && !artwork->colored(asset.id, asset.paint_set) ?
            fitting_page(entry->w, entry->h) : Focal_vectorPageSize(artwork, &asset), j;
        /* Stock artwork with no page (a bitmap kind the page renderer cannot
         * draw) is left out of the frame instead of ending the runtime. */
        if (!required) continue;
        if (required != X70_VECTORS_NATIVE_PAGE) continue;
        for (j = 0; j < wanted->vector_count; ++j)
            if (wanted->vectors[j].id == asset.id && wanted->vectors[j].size == asset.size &&
                wanted->vectors[j].width == asset.width &&
                wanted->vectors[j].paint_set == asset.paint_set) break;
        if (j < wanted->vector_count) continue;
        if (entry) x70_vectors_mark_used(cache, entry);
        else {
            if (!*budget) { ++*missing; continue; }
            --*budget;
        }
        if (wanted->vector_count == X70_VECTORS_MAX) return -1;
        wanted->vectors[wanted->vector_count++] = asset;
    }
    return 0;
}

int Focal_screenVectorsPrepare(struct x70_vectors *cache, const struct Focal_Artwork *artwork,
                                  const struct Focal_VectorDescriptors *descriptors,
                                  unsigned int budget)
{
    struct Focal_LayoutAssets wanted = {0};
    unsigned int missing = 0, retained_missing = 0;
    /* The tree's icons are this frame's working set; a full atlas evicts
     * the least recently used of the others. */
    x70_vectors_frame(cache);
    /* Fails only when the visible icons alone exceed the atlas. */
    if (want_icons(cache, artwork, &descriptors->visible, 0, &wanted, &budget, &missing)) return -1;
    const int failed = Focal_prepareLayoutVectors(&wanted, cache, artwork, 0, 0);
    unsigned int resident = 0;
    for (unsigned int i = 0; i < wanted.vector_count; ++i)
        resident += x70_vectors_find_painted(cache, wanted.vectors[i].id, wanted.vectors[i].size, wanted.vectors[i].width,
                                             wanted.vectors[i].paint_set) != 0;
    /* An artwork that keeps failed icons missing reports no failure for a full table either. */
    const int crowded = !failed && resident < wanted.vector_count && resident < cache->count &&
        cache->count == X70_VECTORS_MAX;
    if (failed || crowded) {
        if (resident == cache->count) return -1;
        /* A few visible icons can pin shelves that also hold old artwork.
         * Repack the requested icons once, reusing the allocated textures. */
        x70_vectors_reset(cache);
        if (Focal_prepareLayoutVectors(&wanted, cache, artwork, 0, 0)) return -1;
    }
    /* Retained and incoming layers' icons take what room is left. Those that
     * do not fit are not counted missing: another frame would not place them. */
    wanted.vector_count = 0;
    if (want_icons(cache, artwork, &descriptors->retained, &descriptors->visible, &wanted, &budget,
                   &retained_missing) ||
        Focal_prepareLayoutVectors(&wanted, cache, artwork, 0, 0)) return (int)missing;
    return (int)(missing + retained_missing);
}

static int icon_atlas_pinned(const struct x70_vectors *icons)
{
    if (!icons || !icons->frame || !icons->page_limit) return 0;
    for (unsigned int page = 0; page < icons->page_limit; ++page)
        if (icons->page_used[page] != icons->frame) return 0;
    return 1;
}

int Focal_PageVectors_configure(struct Focal_PageVectors *page,
                                const struct Focal_Artwork *artwork,
                                unsigned int size)
{
    struct x70_vectors *cache = &page->cache;
    if (size == cache->page_size) return 0;
    Focal_PageVectors_close(page);
    /* Colored stock layers need alpha for coverage. Pages up to 256
     * texels keep stock's 8-bit color, so stock artwork draws as stock
     * paints it; the largest pages take RGBA4444, which still fits
     * several of them in the budget. RGB565 and RGBA5551 discard edge
     * coverage. */
    const enum x70_vectors_format format = size <= X70_VECTORS_PAGE ?
        X70_VECTORS_RGBA8 : X70_VECTORS_RGBA4;
    x70_vectors_init(cache, size, format);
    unsigned int pages = artwork->budget_bytes /
        (size * size * (format == X70_VECTORS_RGBA8 ? 4u : 2u)) - 1u;
    if (pages > X70_VECTORS_PAGES) pages = X70_VECTORS_PAGES;
    return x70_vectors_set_page_limit(cache, pages);
}

int Focal_PageVectors_prepare(struct Focal_PageVectors *page,
                              const struct Focal_Artwork *artwork,
                                const struct Focal_VectorDescriptors *descriptors,
                                const struct x70_vectors *icons, int keep)
{
    struct Focal_VectorAsset wanted[X70_VECTORS_MAX];
    const int icons_pinned = icon_atlas_pinned(icons);
    unsigned char overflow[X70_VECTORS_MAX];
    unsigned int count = 0, size = 0, i;
    struct x70_vectors *cache = &page->cache;
    for (i = 0; i < descriptors->visible.count; ++i) {
        struct Focal_VectorAsset asset = descriptors->visible.items[i];
        unsigned int height = asset.size, required;
        if (x70_vectors_find_painted(icons, asset.id, height, asset.width, asset.paint_set))
            continue;
        const struct x70_vector *cached = x70_vectors_find_painted(cache, asset.id, height,
                                                                   asset.width, asset.paint_set);
        /* A cached cell may be a crop smaller than its page: the cache's own
         * page size, not the cell, keeps the page from being reinitialized
         * (and every cell re-rasterized) once all its vectors are cached. */
        required = cached ? cache->page_size : Focal_vectorPageSize(artwork, &asset);
        if (!required) continue;
        const int spills = required == X70_VECTORS_NATIVE_PAGE;
        if (spills) {
            if (!icons_pinned) continue;
            required = X70_VECTORS_PAGE;
        }
        if (required > size) size = required;
        if (count == X70_VECTORS_MAX) return -1;
        overflow[count] = spills;
        wanted[count++] = asset;
    }
    if (!count) {
        if (!keep) Focal_PageVectors_close(page);
        return 0;
    }
    if (Focal_PageVectors_configure(page, artwork, size)) return -1;
    /* The live page is this frame's working set. Artwork it no longer shows
     * (another Fn marker, a page under a popup) stays cached until its page
     * is the least recently used one a new entry needs, so moving focus back
     * or closing a popup draws from the atlas instead of rendering again. */
    x70_vectors_frame(cache);
    for (i = 0; i < count; ++i)
        x70_vectors_mark_used(cache, x70_vectors_find_painted(cache, wanted[i].id,
                                                              wanted[i].size, wanted[i].width,
                                                              wanted[i].paint_set));
    unsigned int prepared = 0;
    int repacked = 0;
    if (!artwork->cells_per_frame) {
        /* Rasterize the missing icons in batches: each ensure call pays a GL
         * finish and two EGL switches around its OpenVG pass, which costs
         * more than a small icon. What a batch cannot place, the loop below
         * prepares one icon at a time. */
        struct Focal_LayoutAssets missing = {0};
        for (i = 0; i < count; ++i)
            if (!x70_vectors_find_painted(cache, wanted[i].id, wanted[i].size, wanted[i].width,
                                          wanted[i].paint_set))
                missing.vectors[missing.vector_count++] = wanted[i];
        if (missing.vector_count > 1u)
            (void)Focal_prepareLayoutVectors(&missing, cache, artwork, 0, 0);
    }
    for (i = 0; i < count; ++i) {
        if (x70_vectors_find_painted(cache, wanted[i].id, wanted[i].size, wanted[i].width,
                                     wanted[i].paint_set))
            continue;
        if (artwork->cells_per_frame && prepared >= artwork->cells_per_frame) continue;
        if (artwork->ensure(cache, &wanted[i], 1, wanted[i].size) && !overflow[i]) {
            /* A full entry table whose every page also holds a visible cell
             * has nothing to evict (X-E2S: Q's artwork at the viewfinder's
             * and the LCD's sizes, P0-5b). Repack the visible cells once,
             * reusing the allocated textures, as the screen atlas does. */
            if (repacked) {
                /* Still refused, for example a texture the graphics pool has
                 * no room for: the page draws without this cell and a later
                 * frame tries again, as the icon atlas does. */
                if (artwork->keep_failed_missing) continue;
                return -1;
            }
            repacked = 1;
            x70_vectors_reset(cache);
            x70_vectors_frame(cache);
            prepared = 0;
            i = (unsigned int)-1;
            continue;
        }
        ++prepared;
    }
    return 0;
}
