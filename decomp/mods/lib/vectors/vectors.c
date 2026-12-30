/* Filling the atlas: placing cells on pages, evicting, and handing them to
 * the back end that rasterizes (render.c on the X70). lookup.c holds the
 * state and the lookups. */
#include "include/x70_vectors.h"
#include <string.h>

static unsigned int rasterized_count;
unsigned int x70_vectors_rasterized(void) { return rasterized_count; }

/* Cells rasterized before the artwork data changed are not looked up again. */
static void drop_changed_artwork(struct x70_vectors *v)
{
    if (v->artwork_revision != FM_Vectors_artworkRevision()) x70_vectors_reset(v);
}

int x70_vectors_render_with(struct x70_vectors *v,
                            const struct x70_vector *entries,
                            unsigned int count, x70_vectors_draw_fn draw);
int x70_vectors_measure(unsigned int id, unsigned int height,
                        unsigned int *width_out);
int x70_vectors_stock_draw(const struct x70_vector *entries,
                           unsigned int count, unsigned int page);

/* Where the next cell of a batch goes. A batch advances a copy of the cursor
 * and commits it only after every cell is placed and rendered. */
struct shelf {
    unsigned int page, x, y, height;
};

static struct shelf shelf_of(const struct x70_vectors *v)
{
    struct shelf shelf = {v->page, v->shelf_x, v->shelf_y, v->shelf_height};
    return shelf;
}

static void set_shelf(struct x70_vectors *v, struct shelf shelf)
{
    v->page = shelf.page;
    v->shelf_x = shelf.x;
    v->shelf_y = shelf.y;
    v->shelf_height = shelf.height;
}

/* An entry of width 0 fills a box of any width, and a width of 0 asks for
 * any (lookup.c). */
static int same_width(unsigned int entry, unsigned int width)
{
    return !entry || !width || entry == width;
}

/* Committed entries and the batch's pending cells both occupy pages. */
static int page_holds(const struct x70_vectors *v, const struct x70_vector *pending,
                      unsigned int pending_count, unsigned int page)
{
    unsigned int i;
    for (i = 0; i < v->count; ++i)
        if (v->entries[i].page == page) return 1;
    for (i = 0; i < pending_count; ++i)
        if (pending[i].page == page) return 1;
    return 0;
}

static int empty_page(const struct x70_vectors *v, const struct x70_vector *pending,
                      unsigned int pending_count, unsigned int *page)
{
    unsigned int p;
    for (p = 0; p < v->page_limit; ++p) {
        if (page_holds(v, pending, pending_count, p)) continue;
        *page = p;
        return 0;
    }
    return -1;
}

/* The least recently used page that holds entries and is not part of this
 * frame's working set. Pages stamped this frame hold this batch's pending
 * cells, so a batch never evicts its own entries; a stale fill page goes like
 * any other. */
static int victim_page(const struct x70_vectors *v, const struct x70_vector *pending,
                       unsigned int pending_count, unsigned int *page)
{
    unsigned int p, best = 0, found = 0;
    for (p = 0; p < v->page_limit; ++p) {
        if (v->page_used[p] == v->frame ||
            !page_holds(v, pending, pending_count, p)) continue;
        if (!found || (int)(v->page_used[p] - v->page_used[best]) < 0) {
            best = p;
            found = 1;
        }
    }
    if (!found) return -1;
    *page = best;
    return 0;
}

/* Drops every committed entry on page and leaves the cursor empty on it. */
static void evict_page(struct x70_vectors *v, unsigned int page, struct shelf *shelf)
{
    unsigned int i, kept = 0, count = v->count;
    for (i = 0; i < count; ++i)
        if (v->entries[i].page != page) v->entries[kept++] = v->entries[i];
    for (i = kept; i < count; ++i) v->entries[i] = (struct x70_vector){0};
    v->count = kept;
    x70_vectors_changed(v);
    ++v->evictions;
    shelf->page = page;
    shelf->x = shelf->y = shelf->height = 0;
}

static int evict_victim(struct x70_vectors *v, const struct x70_vector *pending,
                        unsigned int pending_count, struct shelf *shelf)
{
    unsigned int page;
    if (victim_page(v, pending, pending_count, &page)) return -1;
    evict_page(v, page, shelf);
    return 0;
}

/* Rendering found no memory for a page this batch opened: the atlas keeps
 * the pages below it, which it already holds, and its next cell evicts one
 * of them. 1 when the limit dropped. */
static int lower_page_limit(struct x70_vectors *v, const struct x70_vector *pending,
                            unsigned int pending_count)
{
    unsigned int i, page = v->page_limit;
    for (i = 0; i < pending_count; ++i)
        if (!v->textures[pending[i].page] && pending[i].page < page) page = pending[i].page;
    if (!page || page >= v->page_limit) return 0;
    v->page_limit = page;
    v->page = page;
    v->shelf_x = v->shelf_height = 0;
    v->shelf_y = v->page_size;
    return 1;
}

/* Places one cell at the cursor and stamps its page as used this frame.
 * An empty page is preferred to eviction; a full table or atlas evicts. */
static int place_cell(struct x70_vectors *v, const struct x70_vector *pending,
                      unsigned int pending_count, struct shelf *shelf,
                      unsigned int width, unsigned int height,
                      struct x70_vector *entry)
{
    unsigned int cell_width = width + 2, cell_height = height + 2;

    if (!width || !height || cell_width > v->page_size ||
        cell_height > v->page_size) return -1;
    if (v->count + pending_count >= X70_VECTORS_MAX &&
        evict_victim(v, pending, pending_count, shelf)) return -1;
    if (shelf->x + cell_width > v->page_size) {
        shelf->x = 0;
        shelf->y += shelf->height;
        shelf->height = 0;
    }
    if (shelf->y + cell_height > v->page_size) {
        unsigned int page;
        if (!empty_page(v, pending, pending_count, &page)) {
            shelf->page = page;
            shelf->x = shelf->y = shelf->height = 0;
        } else if (evict_victim(v, pending, pending_count, shelf)) {
            return -1;
        }
    }

    entry->page = (unsigned char)shelf->page;
    entry->x = (unsigned short)(shelf->x + 1);
    entry->y = (unsigned short)(shelf->y + 1);
    entry->w = (unsigned short)width;
    entry->h = (unsigned short)height;
    v->page_used[shelf->page] = v->frame;
    shelf->x += cell_width;
    shelf->height = shelf->height > cell_height ? shelf->height : cell_height;
    return 0;
}

int x70_vectors_ensure(struct x70_vectors *v, const unsigned int *ids,
                       unsigned int count, unsigned int height)
{
    return x70_vectors_ensure_with(v, ids, count, height,
                                   x70_vectors_measure, x70_vectors_stock_draw);
}

int x70_vectors_ensure_with(struct x70_vectors *v, const unsigned int *ids,
                            unsigned int count, unsigned int height,
                            x70_vectors_measure_fn measure,
                            x70_vectors_draw_fn draw)
{
    struct x70_vector_request requests[X70_VECTORS_MAX];
    unsigned int i;
    if (!v || (count && !ids) || count > X70_VECTORS_MAX) return -1;
    for (i = 0; i < count; ++i) requests[i] = (struct x70_vector_request){ids[i], 0, 0};
    return x70_vectors_ensure_painted_with(v, requests, count, height, measure, draw);
}

int x70_vectors_ensure_painted_with(struct x70_vectors *v,
                                    const struct x70_vector_request *requests,
                                    unsigned int count, unsigned int height,
                                    x70_vectors_measure_fn measure,
                                    x70_vectors_draw_fn draw)
{
    struct x70_vector pending[X70_VECTORS_MAX];
    struct shelf shelf;
    unsigned int pending_count = 0, i, j;

    if (!v || (count && !requests) || !measure || !draw || !height ||
        height > X70_VECTORS_MAX_SIZE ||
        v->count > X70_VECTORS_MAX) return -1;
    if (!count) return 0;

    drop_changed_artwork(v);
    shelf = shelf_of(v);
    for (i = 0; i < count; ++i) {
        struct x70_vector entry = {0};
        const int stock = measure == x70_vectors_measure;
        /* Only a stock GVFF is rasterized for its width; other artwork fills
         * its box at its measured width. */
        unsigned int width = stock ? requests[i].width : 0;
        unsigned int id = requests[i].id, paint_set = requests[i].paint_set;
        const struct x70_vector *hit;
        if (!width && measure(id, height, &width)) return -1;
        if (!width || width > X70_VECTORS_MAX_SIZE) return -1;
        hit = x70_vectors_find_painted(v, id, height, stock ? width : 0, paint_set);
        if (hit) {
            x70_vectors_mark_used(v, hit);
            continue;
        }
        for (j = 0; j < pending_count; ++j)
            if (pending[j].id == id && pending[j].height == height &&
                same_width(pending[j].width, stock ? width : 0) &&
                pending[j].paint_set == paint_set) break;
        if (j != pending_count) continue;
        /* A stock GVFF's canvas is mostly its bounds plate: store the painted
         * bounds instead, with the place they had in the canvas. */
        unsigned int cell_width = width, cell_height = height;
        if (stock) {
            unsigned int left, top, right, bottom;
            if (!x70_vectors_ink_bounds(id, height, width, height,
                                        &left, &top, &right, &bottom)) {
                entry.canvas_w = (unsigned short)width;
                entry.canvas_h = (unsigned short)height;
                entry.origin_x = (unsigned short)left;
                entry.origin_y = (unsigned short)top;
                cell_width = right - left;
                cell_height = bottom - top;
            }
        }
        if (place_cell(v, pending, pending_count, &shelf, cell_width, cell_height, &entry))
            return -1;
        entry.id = id;
        entry.paint_set = (unsigned char)paint_set;
        entry.height = (unsigned short)height;
        entry.width = (unsigned short)(stock ? width : 0);
        pending[pending_count++] = entry;
    }

    if (!pending_count) return 0;
    if ((i = (unsigned int)x70_vectors_render_with(v, pending, pending_count, draw))) {
        if ((int)i == X70_VECTORS_PAGE_UNAVAILABLE && lower_page_limit(v, pending, pending_count))
            return x70_vectors_ensure_painted_with(v, requests, count, height, measure, draw);
        return -1;
    }
    rasterized_count += pending_count;
    for (i = 0; i < pending_count; ++i)
        v->entries[v->count++] = pending[i];
    set_shelf(v, shelf);
    x70_vectors_changed(v);
    return 0;
}

void x70_vectors_destroy(struct x70_vectors *v)
{
    extern void x70_vectors_render_destroy(struct x70_vectors *v);
    unsigned int i;
    if (!v) return;
    x70_vectors_render_destroy(v);
    for (i = 0; i < X70_VECTORS_MAX; ++i)
        v->entries[i] = (struct x70_vector){0};
    v->count = 0;
    v->shelf_x = 0;
    v->shelf_y = 0;
    v->shelf_height = 0;
    v->page = 0;
    for (i = 0; i < X70_VECTORS_PAGES; ++i) v->textures[i] = 0;
    for (i = 0; i < X70_VECTORS_PAGES; ++i) v->page_used[i] = 0;
    v->frame = v->evictions = 0;
    v->surface = 0;
    v->page_size = 0;
    x70_vectors_changed(v);
}


int x70_vectors_render_shadow_with(struct x70_vectors *, const struct x70_vector *,
                                    unsigned int, x70_vectors_draw_fn);
int x70_vectors_ensure_shadow_with(struct x70_vectors *v, const unsigned int *ids,
                                    unsigned int count, unsigned int height,
                                    x70_vectors_measure_fn measure,
                                    x70_vectors_draw_fn draw)
{
    struct x70_vector pending[X70_VECTORS_MAX];
    struct shelf shelf;
    unsigned int n = 0, i, j;
    if (!v || (count && !ids) || !measure || !draw || !height ||
        height > X70_VECTORS_MAX_SIZE || v->count > X70_VECTORS_MAX) return -1;
    drop_changed_artwork(v);
    shelf = shelf_of(v);
    for (i = 0; i < count; ++i) {
        struct x70_vector entry = {0};
        const struct x70_vector *hit;
        unsigned int source = x70_vectors_shadow_source(ids[i]);
        unsigned int pad = x70_vectors_shadow_padding(ids[i]), width;
        if (!source || height <= 2u * pad) return -1;
        hit = x70_vectors_find(v, ids[i], height);
        if (hit) {
            x70_vectors_mark_used(v, hit);
            continue;
        }
        for (j = 0; j < n; ++j) if (pending[j].id == ids[i]) break;
        if (j != n) continue;
        if (measure(source, height - 2u * pad, &width)) return -1;
        if (!width || width > X70_VECTORS_MAX_SIZE - 2u * pad ||
            place_cell(v, pending, n, &shelf, (width + 2u * pad + 1u) / 2u,
                       (height + 1u) / 2u, &entry)) return -1;
        entry.id = ids[i]; entry.height = (unsigned short)height;
        pending[n++] = entry;
    }
    if (!n) return 0;
    if ((i = (unsigned int)x70_vectors_render_shadow_with(v, pending, n, draw))) {
        if ((int)i == X70_VECTORS_PAGE_UNAVAILABLE && lower_page_limit(v, pending, n))
            return x70_vectors_ensure_shadow_with(v, ids, count, height, measure, draw);
        return -1;
    }
    rasterized_count += n;
    for (i = 0; i < n; ++i) v->entries[v->count++] = pending[i];
    set_shelf(v, shelf);
    x70_vectors_changed(v);
    return 0;
}
