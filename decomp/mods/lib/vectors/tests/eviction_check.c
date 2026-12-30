#include "x70_vectors.h"
#include "utest.h"

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

/* Ids of 1000 and up are 126 texels wide: with a 2-texel border a cell fills a
 * 128-texel native page. Smaller ids are 2 texels wide. */
int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width)
{ *width = id >= 1000 ? 126 : 2; return 0; }
int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                           unsigned int canvas_width, unsigned int canvas_height,
                           unsigned int *left, unsigned int *top,
                           unsigned int *right, unsigned int *bottom)
{
    (void)id; (void)height; (void)canvas_width; (void)canvas_height;
    (void)left; (void)top; (void)right; (void)bottom;
    return -1;
}
int x70_vectors_stock_draw(const struct x70_vector *entries, unsigned int count, unsigned int page)
{ return 0; }
/* Pages the GPU can allocate; a page beyond them is out of memory. */
static unsigned int allocatable = X70_VECTORS_PAGES;
int x70_vectors_render_with(struct x70_vectors *vectors, const struct x70_vector *entries,
                             unsigned int count, x70_vectors_draw_fn draw)
{
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int page = entries[i].page;
        if (vectors->textures[page]) continue;
        if (page >= allocatable) return X70_VECTORS_PAGE_UNAVAILABLE;
        vectors->textures[page] = page + 1;
    }
    return draw(entries, count, entries[0].page);
}
int x70_vectors_render_shadow_with(struct x70_vectors *vectors, const struct x70_vector *entries,
                                    unsigned int count, x70_vectors_draw_fn draw)
{ return 0; }
void x70_vectors_render_destroy(struct x70_vectors *vectors) {}

static void init_native(struct x70_vectors *v, unsigned int pages)
{
    x70_vectors_init(v, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_RGBA8);
    CHECK(!x70_vectors_set_page_limit(v, pages));
}

static int put(struct x70_vectors *v, unsigned int id, unsigned int height)
{
    return x70_vectors_ensure_with(v, &id, 1, height, x70_vectors_measure,
                                   x70_vectors_stock_draw);
}

/* Full pages evict the least recently used page not used this frame. */
UTEST(vectors, least_recently_used_page)
{
    struct x70_vectors v;
    check_result = utest_result;
    init_native(&v, 3);
    CHECK(!put(&v, 1000, 126));
    CHECK(!put(&v, 1001, 126));
    CHECK(!put(&v, 1002, 126));
    CHECK(v.count == 3 && v.page == 2 && v.evictions == 0);
    CHECK(x70_vectors_find(&v, 1000, 126)->page == 0);
    CHECK(x70_vectors_find(&v, 1001, 126)->page == 1);
    CHECK(x70_vectors_find(&v, 1002, 126)->page == 2);

    /* Pages 0 and 2 are this frame's working set, so page 1 goes. */
    x70_vectors_frame(&v);
    x70_vectors_mark_used(&v, x70_vectors_find(&v, 1000, 126));
    x70_vectors_mark_used(&v, x70_vectors_find(&v, 1002, 126));
    CHECK(!put(&v, 1003, 126));
    CHECK(!x70_vectors_find(&v, 1001, 126));
    CHECK(x70_vectors_find(&v, 1000, 126) && x70_vectors_find(&v, 1002, 126));
    CHECK(x70_vectors_find(&v, 1003, 126)->page == 1);
    CHECK(v.count == 3 && v.page == 1 && v.evictions == 1);

    /* Every page is now in this frame's working set: the atlas fails and
     * keeps its state. */
    CHECK(put(&v, 1004, 126) < 0);
    CHECK(v.count == 3 && v.page == 1 && v.evictions == 1);

    /* Pages 0 and 2 were both last used in frame 1; the lower page goes first. */
    x70_vectors_frame(&v);
    CHECK(!put(&v, 1004, 126));
    CHECK(!x70_vectors_find(&v, 1000, 126));
    CHECK(x70_vectors_find(&v, 1004, 126)->page == 0);
    CHECK(x70_vectors_find(&v, 1002, 126) && x70_vectors_find(&v, 1003, 126));
    CHECK(v.count == 3 && v.evictions == 2);

    x70_vectors_reset(&v);
    CHECK(v.frame == 0 && v.evictions == 0 && v.count == 0);
    for (unsigned int i = 0; i < X70_VECTORS_PAGES; ++i) CHECK(v.page_used[i] == 0);
}

/* Recency compares wrap-safe across the frame counter's wrap. */
UTEST(vectors, wrapped_frame_counter)
{
    struct x70_vectors v;
    check_result = utest_result;
    init_native(&v, 3);
    v.frame = 0xffffffffu;
    CHECK(!put(&v, 1000, 126));
    x70_vectors_frame(&v);
    CHECK(!put(&v, 1001, 126));
    x70_vectors_frame(&v);
    CHECK(!put(&v, 1002, 126));
    x70_vectors_frame(&v);
    CHECK(!put(&v, 1003, 126));
    CHECK(!x70_vectors_find(&v, 1000, 126));
    CHECK(x70_vectors_find(&v, 1001, 126) && x70_vectors_find(&v, 1002, 126));
    CHECK(x70_vectors_find(&v, 1003, 126)->page == 0 && v.evictions == 1);
}

/* A full entry table evicts too; with no victim it fails. */
UTEST(vectors, full_entry_table)
{
    struct x70_vectors v;
    unsigned int id;

    check_result = utest_result;
    init_native(&v, X70_VECTORS_PAGES);
    for (id = 1; id <= X70_VECTORS_MAX; ++id) CHECK(!put(&v, id, 2));
    CHECK(v.count == X70_VECTORS_MAX && v.page == 0);
    CHECK(put(&v, 65, 2) < 0);
    CHECK(v.count == X70_VECTORS_MAX && v.evictions == 0 && v.page == 0);

    init_native(&v, X70_VECTORS_PAGES);
    CHECK(!put(&v, 1000, 126));
    for (id = 1; id < X70_VECTORS_MAX; ++id) CHECK(!put(&v, id, 2));
    CHECK(v.count == X70_VECTORS_MAX && v.page == 1);
    x70_vectors_frame(&v);
    CHECK(!put(&v, 64, 2));
    CHECK(!x70_vectors_find(&v, 1000, 126));
    CHECK(x70_vectors_find(&v, 64, 2)->page == 0);
    CHECK(v.count == X70_VECTORS_MAX && v.evictions == 1 && v.page == 0);
}

/* A batch never evicts a page holding an entry it packed earlier. Pages 0, 1
 * and 2 start full with last-used stamps of 0. The batch needs three pages:
 * the first cell evicts page 0, the column evicts page 1 and the last cell
 * evicts page 2. Page 0's entry must survive the batch. */
UTEST(vectors, batch_keeps_its_entries)
{
    struct x70_vectors v;
    unsigned int ids[3] = {1020, 21, 1022};
    check_result = utest_result;
    init_native(&v, 3);
    CHECK(!put(&v, 1010, 126));
    CHECK(!put(&v, 1011, 126));
    CHECK(!put(&v, 1012, 126));
    x70_vectors_frame(&v);
    CHECK(!x70_vectors_ensure_with(&v, ids, 3, 126, x70_vectors_measure,
                                    x70_vectors_stock_draw));
    CHECK(v.count == 3 && v.page == 2 && v.evictions == 3);
    CHECK(x70_vectors_find(&v, 1020, 126)->page == 0);
    CHECK(x70_vectors_find(&v, 21, 126)->page == 1);
    CHECK(x70_vectors_find(&v, 1022, 126)->page == 2);
    CHECK(!x70_vectors_find(&v, 1010, 126) && !x70_vectors_find(&v, 1011, 126) &&
           !x70_vectors_find(&v, 1012, 126));
}

/* A batch's hits are its working set too: a batch that needs another page
 * evicts the stale fill page and keeps the hit's page. */
UTEST(vectors, batch_hits_are_working_set)
{
    struct x70_vectors v;
    unsigned int ids[2] = {30, 1032};
    check_result = utest_result;
    init_native(&v, 2);
    CHECK(!put(&v, 30, 126));
    CHECK(!put(&v, 1031, 126));
    CHECK(v.count == 2 && v.page == 1);
    x70_vectors_frame(&v);
    CHECK(!x70_vectors_ensure_with(&v, ids, 2, 126, x70_vectors_measure,
                                    x70_vectors_stock_draw));
    CHECK(v.count == 2 && v.evictions == 1 && v.page == 1);
    CHECK(x70_vectors_find(&v, 30, 126)->page == 0);
    CHECK(!x70_vectors_find(&v, 1031, 126));
    CHECK(x70_vectors_find(&v, 1032, 126)->page == 1);
}

/* A page the GPU cannot allocate lowers the limit to the pages held; the
 * entry then evicts the least recently used of them. */
UTEST(vectors, unavailable_page_lowers_the_limit)
{
    struct x70_vectors v;
    check_result = utest_result;
    allocatable = 2;
    init_native(&v, 3);
    CHECK(!put(&v, 1000, 126));
    CHECK(!put(&v, 1001, 126));
    x70_vectors_frame(&v);
    x70_vectors_mark_used(&v, x70_vectors_find(&v, 1000, 126));
    CHECK(!put(&v, 1002, 126));
    CHECK(v.page_limit == 2 && v.evictions == 1);
    CHECK(x70_vectors_find(&v, 1000, 126)->page == 0);
    CHECK(!x70_vectors_find(&v, 1001, 126));
    CHECK(x70_vectors_find(&v, 1002, 126)->page == 1);
    /* The next frame evicts the stale fill page, then with both held pages
     * in this frame's working set it fails. */
    x70_vectors_frame(&v);
    x70_vectors_mark_used(&v, x70_vectors_find(&v, 1000, 126));
    CHECK(!put(&v, 1003, 126));
    CHECK(x70_vectors_find(&v, 1003, 126)->page == 1 && !x70_vectors_find(&v, 1002, 126));
    CHECK(put(&v, 1004, 126) < 0);
    CHECK(v.count == 2 && v.page_limit == 2);
    allocatable = X70_VECTORS_PAGES;
}

/* The generation changes with the entries, not with frames or lookups, and a
 * cache initialized again never repeats one it had. */
UTEST(vectors, generation_follows_the_entries)
{
    struct x70_vectors v, w;
    check_result = utest_result;
    init_native(&v, 1);
    const unsigned int empty = v.generation;
    CHECK(empty != 0);
    CHECK(!put(&v, 1000, 126));
    const unsigned int one = v.generation;
    CHECK(one != empty);
    x70_vectors_frame(&v);
    x70_vectors_mark_used(&v, x70_vectors_find(&v, 1000, 126));
    CHECK(!put(&v, 1000, 126));
    CHECK(v.generation == one);
    /* The full page is evicted for the next entry. */
    x70_vectors_frame(&v);
    CHECK(!put(&v, 1001, 126));
    CHECK(v.generation != one && v.evictions == 1);
    const unsigned int evicted = v.generation;
    x70_vectors_reset(&v);
    CHECK(v.generation != evicted);
    init_native(&w, 1);
    CHECK(w.generation != v.generation && w.generation != empty);
    x70_vectors_destroy(&v);
    CHECK(v.generation != w.generation);
}

UTEST_MAIN()
