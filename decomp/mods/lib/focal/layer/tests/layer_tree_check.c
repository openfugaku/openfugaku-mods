/* Host checks for the layer tree: structure, change marks, maps, damage, hit
 * testing and compaction. Display lists come from display_list.c. */
#include "focal_layer_tree.h"

#include "utest.h"
#include <string.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

#define CHECK_VALUE(condition) do { \
    if (!(condition)) *check_result = UTEST_TEST_FAILURE; \
} while (0)

static int near(float a, float b)
{
    float d = a - b;
    return d < 1e-3f && d > -1e-3f;
}

#define LAYERS 24
#define ITEMS 256
#define TEXT_BYTES 512

static struct Focal_Layer layers[LAYERS];
static struct Focal_DLItem items[ITEMS];
static char text[TEXT_BYTES];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_DLSpan *compact_spans[LAYERS];

static void reset(uint16_t capacity)
{
    memset(layers, 0, sizeof layers);
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, capacity, &arena, compact_spans);
}

static struct Focal_DLSpan rect_content(int x);
static struct Focal_DLSpan item_content(enum Focal_DLOp op, int x, int y, int w, int h);

/* A layer at the frame whose content paints (a rectangle), as the layers
 * these checks damage. */
static uint16_t add_layer(uint16_t parent, uint32_t id, uint16_t flags,
                          float x, float y, float width, float height)
{
    uint16_t index = Focal_Layer_add(&tree, parent, id, flags);
    if (index != FOCAL_LAYER_NONE) {
        Focal_Layer_setFrame(&tree, index, x, y, width, height);
        Focal_Layer_setContent(&tree, index, rect_content(0));
    }
    return index;
}

static unsigned int damage_at(int width, int height, struct FM_Rect *out,
                              unsigned int capacity)
{
    return Focal_LayerTree_damage(&tree, width, height, out, 0, capacity);
}

static int is_rect(const int16_t *box, int x0, int y0, int x1, int y1)
{
    return box[0] == x0 && box[1] == y0 && box[2] == x1 && box[3] == y1;
}

static int is_damage(struct FM_Rect r, int x0, int y0, int x1, int y1)
{
    return FM_Rect_equal(r, (struct FM_Rect){x0, y0, x1, y1});
}

/* A display list with one rectangle at x, written to the arena. */
static struct Focal_DLSpan rect_content(int x)
{
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {0, 0, 0, 0};
    struct Focal_DLItem *item;

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT);
    CHECK_VALUE(item != 0);
    if (item) {
        item->x = (int16_t)x;
        item->rgba = 0xff0000ffu;
    }
    CHECK_VALUE(Focal_DLWriter_end(&writer, &span) == 0);
    return span;
}

/* One item of `op` at (x, y), w by h, in DL subpixels. */
static struct Focal_DLSpan item_content(enum Focal_DLOp op, int x, int y, int w, int h)
{
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {0, 0, 0, 0};
    struct Focal_DLItem *item;

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, op);
    CHECK_VALUE(item != 0);
    if (item) {
        item->x = (int16_t)x;
        item->y = (int16_t)y;
        item->w = (int16_t)w;
        item->h = (int16_t)h;
        item->rgba = 0xff0000ffu;
    }
    CHECK_VALUE(Focal_DLWriter_end(&writer, &span) == 0);
    return span;
}

UTEST(layer_tree, structure)
{
    check_result = utest_result;
    uint16_t root, a, b, c, d, e, f, g;
    reset(LAYERS);

    root = add_layer(FOCAL_LAYER_NONE, 100, 0, 0, 0, 200, 200);
    CHECK(root == 0);
    CHECK(Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 101, 0) == FOCAL_LAYER_NONE);
    a = add_layer(root, 1, 0, 0, 0, 10, 10);
    b = add_layer(root, 2, 0, 0, 0, 10, 10);
    c = add_layer(a, 3, 0, 0, 0, 5, 5);
    CHECK(a == 1 && b == 2 && c == 3);
    CHECK(Focal_Layer_add(&tree, 9, 4, 0) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_find(&tree, 1) == a);
    CHECK(Focal_Layer_find(&tree, 3) == c);
    CHECK(Focal_Layer_find(&tree, 99) == FOCAL_LAYER_NONE);

    /* Move c from a to be b's first child. */
    Focal_Layer_move(&tree, c, b, FOCAL_LAYER_NONE);
    CHECK(layers[a].model.first_child == FOCAL_LAYER_NONE);
    CHECK(layers[b].model.first_child == c);
    CHECK(layers[c].model.parent == b);
    CHECK(Focal_Layer_find(&tree, 3) == c);

    /* Root children: a, b, then d. Reorder to d, a, b and then d, b, a. */
    d = add_layer(root, 4, 0, 0, 0, 10, 10);
    Focal_Layer_move(&tree, d, root, FOCAL_LAYER_NONE);
    CHECK(layers[root].model.first_child == d);
    CHECK(layers[d].model.next_sibling == a);
    CHECK(layers[a].model.next_sibling == b);
    Focal_Layer_move(&tree, a, root, b);
    CHECK(layers[root].model.first_child == d);
    CHECK(layers[d].model.next_sibling == b);
    CHECK(layers[b].model.next_sibling == a);
    CHECK(layers[a].model.next_sibling == FOCAL_LAYER_NONE);

    /* A layer cannot move under its own descendant. */
    Focal_Layer_move(&tree, b, c, FOCAL_LAYER_NONE);
    CHECK(layers[b].model.parent == root);

    /* Removing b takes its subtree (c) with it. Freed slots are reused last
     * freed first: b's slot, then c's. */
    Focal_Layer_remove(&tree, b);
    CHECK(Focal_Layer_find(&tree, 2) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_find(&tree, 3) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_find(&tree, 0) == FOCAL_LAYER_NONE);
    CHECK(layers[root].model.first_child == d);
    CHECK(layers[d].model.next_sibling == a);
    CHECK(layers[a].model.next_sibling == FOCAL_LAYER_NONE);

    e = add_layer(root, 5, 0, 0, 0, 10, 10);
    f = add_layer(root, 6, 0, 0, 0, 10, 10);
    g = add_layer(root, 7, 0, 0, 0, 10, 10);
    CHECK(e == 2 && f == 3 && g == 5);
    CHECK(layers[e].model.id == 5 && layers[f].model.id == 6);
    CHECK(Focal_Layer_find(&tree, 5) == e);
    CHECK(Focal_Layer_find(&tree, 2) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_find(&tree, 0) == FOCAL_LAYER_NONE);
    CHECK(layers[a].model.next_sibling == e);
    CHECK(layers[e].model.next_sibling == f);
    CHECK(layers[f].model.next_sibling == g);

    /* Removing a layer frees its slot and unlinks it from its parent. */
    Focal_Layer_remove(&tree, g);
    CHECK(Focal_Layer_find(&tree, 7) == FOCAL_LAYER_NONE);
    CHECK(layers[f].model.next_sibling == FOCAL_LAYER_NONE);
}

UTEST(layer_tree, root_removal_and_full_table)
{
    check_result = utest_result;
    uint16_t root, a;
    struct FM_Rect out[4];

    reset(2);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 100, 100);
    a = add_layer(root, 2, 0, 0, 0, 10, 10);
    CHECK(a == 1);
    CHECK(Focal_Layer_add(&tree, root, 3, 0) == FOCAL_LAYER_NONE);
    Focal_Layer_remove(&tree, a);
    CHECK(add_layer(root, 3, 0, 0, 0, 10, 10) == 1);

    Focal_LayerTree_drawn(&tree, 100, 100);
    Focal_Layer_remove(&tree, root);
    CHECK(Focal_Layer_find(&tree, 1) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_find(&tree, 3) == FOCAL_LAYER_NONE);
    CHECK(damage_at(100, 100, out, 4) == 1);
    CHECK(is_damage(out[0], 0, 0, 100, 100));
    Focal_LayerTree_drawn(&tree, 100, 100);

    /* An emptied tree takes a new root at index 0. */
    CHECK(Focal_Layer_add(&tree, 0, 4, 0) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 4, 0) == 0);
    Focal_LayerTree_compact(&tree);
    CHECK(Focal_Layer_find(&tree, 4) == 0);

    /* A live zero id is distinct from an earlier freed slot's zero id. */
    reset(3);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 100, 100);
    a = add_layer(root, 2, 0, 0, 0, 10, 10);
    uint16_t zero = add_layer(root, 0, 0, 0, 0, 10, 10);
    Focal_Layer_remove(&tree, a);
    CHECK(Focal_Layer_find(&tree, 0) == zero);
    Focal_Layer_remove(&tree, zero);
    CHECK(Focal_Layer_find(&tree, 0) == FOCAL_LAYER_NONE);
}

UTEST(layer_tree, removed_box_damage)
{
    check_result = utest_result;
    uint16_t root, c1, c2;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    c1 = add_layer(root, 2, 0, 10, 10, 20, 20);
    c2 = add_layer(root, 3, 0, 60, 60, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[c1].draw.drawn_box, 10, 10, 30, 30));
    CHECK(is_rect(layers[c2].draw.drawn_box, 60, 60, 80, 80));

    /* Two removed boxes join into their bounding rectangle. */
    Focal_Layer_remove(&tree, c1);
    Focal_Layer_remove(&tree, c2);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 10, 10, 80, 80));

    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

/* A frame that was built but not drawn passes its damage on: the next
 * damage adds to it, disjoint, without repainting the whole tree. */
UTEST(layer_tree, damage_adds_to_held_damage)
{
    check_result = utest_result;
    uint16_t root, c1;
    struct FM_Rect out[4] = {{100, 100, 120, 120}};

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    c1 = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(Focal_LayerTree_damage(&tree, 200, 200, out, 1, 4) == 1);
    CHECK(is_damage(out[0], 100, 100, 120, 120));

    Focal_Layer_setFrame(&tree, c1, 140, 10, 20, 20);
    CHECK(Focal_LayerTree_damage(&tree, 200, 200, out, 1, 4) == 3);
    CHECK(is_damage(out[0], 100, 100, 120, 120));
}

/* A layer whose items all went away paints nothing, and clears what it drew:
 * the shooting display's icons for the capture's empty screen. */
UTEST(layer_tree, emptied_layer_clears_what_it_drew)
{
    check_result = utest_result;
    const struct Focal_DLSpan empty = {0, 0, 0, 0};
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 100, 100);
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 20 * 8, 30 * 8, 8 * 8, 8 * 8));
    Focal_LayerTree_drawn(&tree, 200, 200);

    Focal_Layer_setContent(&tree, x, empty);
    CHECK(layers[x].model.paints == 0);
    CHECK(damage_at(200, 200, out, 4) == 1);
    /* The image's box in the layer, one pixel more on each side. */
    CHECK(is_damage(out[0], 29, 39, 39, 49));

    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);
    /* It paints again. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 20 * 8, 30 * 8, 8 * 8, 8 * 8));
    CHECK(damage_at(200, 200, out, 4) == 1);
}

UTEST(layer_tree, setters_mark_real_changes)
{
    check_result = utest_result;
    uint16_t root, x;
    int16_t rect[4] = {5, 5, 15, 15};
    struct Focal_DLSpan span;
    unsigned int revision;

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);

#define STEP(call, expected) \
    do { call; CHECK(layers[x].draw.changes == (expected)); \
         Focal_LayerTree_drawn(&tree, 200, 200); } while (0)

    STEP(Focal_Layer_setFrame(&tree, x, 10, 10, 20, 20), 0);
    STEP(Focal_Layer_setFrame(&tree, x, 11, 10, 20, 20), FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(Focal_Layer_setPosition(&tree, x, 0, 0), 0);
    STEP(Focal_Layer_setPosition(&tree, x, 1, 0), FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(Focal_Layer_setBoundsOrigin(&tree, x, 0, 0), 0);
    STEP(Focal_Layer_setBoundsOrigin(&tree, x, 0, 3), FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(Focal_Layer_setScale(&tree, x, 1, 1, 0, 0), 0);
    STEP(Focal_Layer_setScale(&tree, x, 1, 1, 5, 0), 0);
    STEP(Focal_Layer_setOpacity(&tree, x, 1.0f), 0);
    STEP(Focal_Layer_setOpacity(&tree, x, 0.5f), FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(Focal_Layer_setFlags(&tree, x, 0), 0);
    STEP(Focal_Layer_setFlags(&tree, x, FOCAL_LAYER_HIDDEN), FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(Focal_Layer_setHalo(&tree, x, 0.0f), 0);
    STEP(Focal_Layer_setHalo(&tree, x, 2.0f), FOCAL_LAYER_CHANGED_PROPERTIES);
    /* Moving a layer to its current place changes nothing. */
    STEP(Focal_Layer_move(&tree, x, root, FOCAL_LAYER_NONE), 0);

#undef STEP

    span = rect_content(1);
    revision = layers[x].model.content_revision;
    /* The rectangle moved in place: its boxes are the change. */
    Focal_Layer_setContent(&tree, x, span);
    CHECK(layers[x].draw.changes == FOCAL_LAYER_CHANGED_CONTENT);
    CHECK(layers[x].model.content_revision == revision + 1);
    CHECK(layers[x].draw.dirty_count == 2);
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    CHECK(layers[x].draw.changes == FOCAL_LAYER_CHANGED_CONTENT);
    CHECK(layers[x].draw.dirty_count == 2);
    /* More changes keep to the two rectangles. */
    Focal_Layer_setContent(&tree, x, rect_content(2));
    CHECK(layers[x].draw.dirty_count == 2);
    CHECK(layers[x].model.content_revision == revision + 2);
    /* A change that is not in place repaints the whole layer. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_SHADOW, 2, 0, 0, 0));
    CHECK(layers[x].draw.dirty_count == 0);
    CHECK(layers[x].model.content_revision == revision + 3);
    /* After that, a change in place still repaints the whole layer. */
    Focal_Layer_setContent(&tree, x, rect_content(2));
    CHECK(layers[x].draw.dirty_count == 0);
    CHECK(layers[x].model.content_revision == revision + 4);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(layers[x].draw.changes == 0);
    /* The same items laid out again change nothing. */
    Focal_Layer_setContent(&tree, x, rect_content(2));
    CHECK(layers[x].draw.changes == 0);
    CHECK(layers[x].model.content_revision == revision + 4);
}

/* A filter is opaque here: callbacks observe its identity before replacement
 * or removal, while damage still covers every painting descendant. */
static uint32_t removed_filter_ids[8];
static uint8_t removed_filters[8];
static unsigned int removed_filter_count;

static void filter_removed(struct Focal_LayerTree *owner, uint32_t id, uint8_t filter)
{
    unsigned int i;
    int found = 0;
    for (i = 0; i < owner->count; ++i)
        if (owner->layers[i].model.id == id && owner->layers[i].model.filter == filter) found = 1;
    CHECK_VALUE(found);
    CHECK_VALUE(removed_filter_count < 8);
    if (removed_filter_count < 8) {
        removed_filter_ids[removed_filter_count] = id;
        removed_filters[removed_filter_count++] = filter;
    }
}

UTEST(layer_tree, filter_changes_redraw_empty_owner_subtree)
{
    check_result = utest_result;
    struct FM_Rect out[4];
    const int16_t partial[4] = {1, 1, 2, 2};
    reset(LAYERS);
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t owner = Focal_Layer_add(&tree, root, 2, 0);
    const uint16_t child = add_layer(owner, 3, 0, 10, 10, 20, 20);
    const uint16_t grandchild = add_layer(child, 4, 0, 30, 0, 10, 10);
    const uint16_t sibling = add_layer(root, 5, 0, 100, 100, 10, 10);
    Focal_LayerTree_drawn(&tree, 200, 200);
    const uint32_t revision = layers[owner].model.content_revision;
    const uint32_t child_revision = layers[child].model.content_revision;
    Focal_Layer_needsDisplayInRect(&tree, owner, partial);
    Focal_Layer_needsDisplayInRect(&tree, child, partial);
    Focal_Layer_needsDisplayInRect(&tree, grandchild, partial);
    Focal_Layer_setFilter(&tree, owner, 7);
    CHECK(layers[owner].model.filter == 7);
    CHECK(layers[owner].model.content_revision == revision + 1);
    CHECK(layers[child].model.content_revision == child_revision);
    CHECK(layers[owner].draw.changes == FOCAL_LAYER_CHANGED_CONTENT);
    CHECK(layers[child].draw.changes == FOCAL_LAYER_CHANGED_CONTENT);
    CHECK(layers[grandchild].draw.changes == FOCAL_LAYER_CHANGED_CONTENT);
    CHECK(!layers[sibling].draw.changes);
    CHECK(!layers[owner].draw.dirty_count && !layers[child].draw.dirty_count && !layers[grandchild].draw.dirty_count);
    CHECK(damage_at(200, 200, out, 4) == 2);
    CHECK(is_damage(out[0], 10, 10, 30, 30));
    CHECK(is_damage(out[1], 40, 10, 50, 20));
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setFilter(&tree, owner, 7);
    CHECK(!layers[owner].draw.changes && damage_at(200, 200, out, 4) == 0);
    Focal_Layer_filterChanged(&tree, owner);
    CHECK(layers[owner].model.content_revision == revision + 2);
    CHECK(damage_at(200, 200, out, 4) == 2);
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setFilter(&tree, owner, 0);
    CHECK(layers[owner].model.content_revision == revision + 3);
    CHECK(damage_at(200, 200, out, 4) == 2);
}

UTEST(layer_tree, filter_lifetime_replace_clear_remove_and_reuse)
{
    check_result = utest_result;
    reset(LAYERS);
    CHECK(!tree.filter_removed);
    tree.filter_removed = filter_removed;
    removed_filter_count = 0;
    const uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    const uint16_t child = Focal_Layer_add(&tree, root, 2, 0);
    Focal_Layer_setFilter(&tree, child, 7);
    CHECK(removed_filter_count == 0);
    Focal_Layer_setFilter(&tree, child, 8);
    CHECK(removed_filter_count == 1 && removed_filter_ids[0] == 2 && removed_filters[0] == 7);
    Focal_Layer_setFilter(&tree, child, 0);
    CHECK(removed_filter_count == 2 && removed_filters[1] == 8);
    Focal_Layer_setFilter(&tree, child, 0);
    CHECK(removed_filter_count == 2);
    Focal_Layer_setFilter(&tree, child, 9);
    Focal_Layer_remove(&tree, child);
    CHECK(removed_filter_count == 3 && removed_filter_ids[2] == 2 && removed_filters[2] == 9);
    CHECK(!layers[child].model.id && !layers[child].model.filter);
    const uint16_t reused = Focal_Layer_add(&tree, root, 3, 0);
    CHECK(reused == child && !layers[reused].model.filter);
    Focal_Layer_setFilter(&tree, root, 10);
    Focal_Layer_setFilter(&tree, reused, 11);
    Focal_Layer_remove(&tree, root);
    CHECK(removed_filter_count == 5);
    CHECK(removed_filter_ids[3] == 3 && removed_filters[3] == 11);
    CHECK(removed_filter_ids[4] == 1 && removed_filters[4] == 10);
    CHECK(Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 4, 0) == 0);
    CHECK(!layers[0].model.filter);
    Focal_Layer_filterChanged(&tree, FOCAL_LAYER_NONE);
    Focal_Layer_setFilter(&tree, child, 12);
    CHECK(removed_filter_count == 5 && !layers[child].model.filter);
}

UTEST(layer_tree, maps_compose_through_levels)
{
    check_result = utest_result;
    uint16_t root, a, b, q;
    struct Focal_LayerMap map;

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    a = add_layer(root, 2, 0, 10, 20, 100, 50);
    b = add_layer(a, 3, 0, 5, 6, 30, 30);
    Focal_Layer_setPosition(&tree, a, 3, 4);
    Focal_Layer_setScale(&tree, a, 2, 2, 0, 0);
    Focal_Layer_setOpacity(&tree, a, 0.5f);
    Focal_Layer_setBoundsOrigin(&tree, b, 2, 1);

    /* B's frame sits at (5, 6) in A's content, and A scales by 2 about its
     * origin after offsetting by its frame (10, 20) and position (3, 4). */
    Focal_Layer_frameMap(&tree, b, &map);
    CHECK(near(map.scale_x, 2.0f) && near(map.scale_y, 2.0f));
    CHECK(near(map.x, 23.0f) && near(map.y, 36.0f));
    CHECK(near(map.opacity, 0.5f));

    /* Content point (2, 1) is B's bounds origin: its frame's top-left. */
    Focal_Layer_contentMap(&tree, b, &map);
    CHECK(near(map.scale_x, 2.0f) && near(map.scale_y, 2.0f));
    CHECK(near(map.x, 19.0f) && near(map.y, 34.0f));
    CHECK(near(map.opacity, 0.5f));
    CHECK(near(map.x + 2.0f * 2.0f, 23.0f));
    CHECK(near(map.y + 2.0f * 1.0f, 36.0f));

    /* Scaling about an anchor keeps the anchor point in place. */
    q = add_layer(root, 4, 0, 0, 0, 50, 50);
    Focal_Layer_setScale(&tree, q, 2, 2, 10, 10);
    Focal_Layer_frameMap(&tree, q, &map);
    CHECK(near(map.x, -10.0f) && near(map.y, -10.0f));
    CHECK(near(map.x + 2.0f * 10.0f, 10.0f));
    CHECK(near(map.scale_x, 2.0f));

    /* Both maps at once equal the two reads bit for bit, also where rounding
     * depends on the order of the operations. */
    Focal_Layer_setPosition(&tree, root, 0.1f, -7.3f);
    Focal_Layer_setScale(&tree, root, 0.7f, 1.3f, 3.3f, 9.1f);
    Focal_Layer_setPosition(&tree, a, 1.0f / 3.0f, 4.7f);
    Focal_Layer_setBoundsOrigin(&tree, a, 0.3f, 11.9f);
    Focal_Layer_setOpacity(&tree, b, 0.3f);
    for (uint16_t index = root; index <= q; ++index) {
        struct Focal_LayerMap frame, content, both_frame, both_content;
        Focal_Layer_frameMap(&tree, index, &frame);
        Focal_Layer_contentMap(&tree, index, &content);
        Focal_Layer_maps(&tree, index, &both_frame, &both_content);
        CHECK(memcmp(&frame, &both_frame, sizeof frame) == 0);
        CHECK(memcmp(&content, &both_content, sizeof content) == 0);
    }
}

/* Maps are stored and composed again only where something changed: moving
 * a parent recomposes its subtree, and an unchanged subtree costs nothing. */
UTEST(layer_tree, maps_compose_only_what_changed)
{
    check_result = utest_result;
    unsigned int steps = 0;
    struct Focal_LayerMap map;
    uint16_t root, a, b, c, d;

    reset(LAYERS);
    tree.map_steps = &steps;
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    a = add_layer(root, 2, 0, 10, 20, 50, 50);
    b = add_layer(a, 3, 0, 5, 6, 10, 10);
    c = add_layer(root, 4, 0, 100, 0, 50, 50);
    d = add_layer(c, 5, 0, 1, 1, 10, 10);

    /* The first read composes every layer once, top down. */
    Focal_Layer_contentMap(&tree, d, &map);
    CHECK(steps == 5);
    CHECK(near(map.x, 101.0f) && near(map.y, 1.0f));

    /* Nothing changed: content maps are reads, and a frame map is one step
     * from its parent's. */
    steps = 0;
    Focal_Layer_contentMap(&tree, b, &map);
    Focal_Layer_contentMap(&tree, d, &map);
    CHECK(steps == 0);
    Focal_Layer_frameMap(&tree, b, &map);
    CHECK(steps == 1);
    CHECK(near(map.x, 15.0f) && near(map.y, 26.0f));

    /* Moving A recomposes A and B; C and D cost nothing. */
    steps = 0;
    Focal_Layer_setPosition(&tree, a, 3, 4);
    Focal_Layer_contentMap(&tree, d, &map);
    CHECK(steps == 2);
    CHECK(near(map.x, 101.0f) && near(map.y, 1.0f));
    Focal_Layer_contentMap(&tree, b, &map);
    CHECK(steps == 2);
    CHECK(near(map.x, 18.0f) && near(map.y, 30.0f));

    /* A change deep in the tree recomposes only that layer. */
    steps = 0;
    Focal_Layer_setBoundsOrigin(&tree, d, 2, 3);
    Focal_Layer_contentMap(&tree, d, &map);
    CHECK(steps == 1);
    CHECK(near(map.x, 99.0f) && near(map.y, -2.0f));

    /* The root's opacity reaches every descendant, and moves no layer:
     * nothing is composed. */
    steps = 0;
    Focal_Layer_setOpacity(&tree, root, 0.5f);
    Focal_Layer_contentMap(&tree, d, &map);
    CHECK(steps == 0);
    CHECK(near(map.opacity, 0.5f));

    /* A moved layer composes under its new parent; only it is stale. */
    steps = 0;
    Focal_Layer_move(&tree, b, c, d);
    Focal_Layer_contentMap(&tree, b, &map);
    CHECK(steps == 1);
    CHECK(near(map.x, 105.0f) && near(map.y, 6.0f));
    CHECK(near(map.opacity, 0.5f));

    /* Several changes under one parent compose once per layer. */
    steps = 0;
    Focal_Layer_setPosition(&tree, c, 1, 0);
    Focal_Layer_setPosition(&tree, c, 2, 0);
    Focal_Layer_setPosition(&tree, b, 0, 1);
    Focal_Layer_contentMap(&tree, b, &map);
    CHECK(steps == 3);
    CHECK(near(map.x, 107.0f) && near(map.y, 7.0f));
}

/* A dim is how much a layer's and its descendants' colors are darkened:
 * clamped, marked only when it changes, composed like opacity, and its
 * layers' boxes are damage. */
UTEST(layer_tree, dim_clamps_marks_and_composes)
{
    check_result = utest_result;
    uint16_t root, a, b, other;
    struct Focal_LayerMap frame, content;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    a = add_layer(root, 2, 0, 10, 20, 100, 50);
    b = add_layer(a, 3, 0, 5, 6, 30, 30);
    other = add_layer(root, 4, 0, 150, 150, 20, 20);
    Focal_Layer_maps(&tree, b, &frame, &content);
    CHECK(frame.dim == 0 && content.dim == 0);
    Focal_LayerTree_drawn(&tree, 200, 200);

#define STEP(value, stored, expected) \
    do { Focal_Layer_setDim(&tree, a, (value)); \
         CHECK(layers[a].model.dim == (stored)); \
         CHECK(layers[a].draw.changes == (expected)); \
         Focal_LayerTree_drawn(&tree, 200, 200); } while (0)
    STEP(0.0f, 0, 0);
    STEP(-3.0f, 0, 0);
    STEP(0.4f, 102, FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(0.4f, 102, 0);
    STEP(2.5f, 255, FOCAL_LAYER_CHANGED_PROPERTIES);
    STEP(1.0f, 255, 0);
#undef STEP

    /* The light each leaves multiplies: 0.8 * 0.6 of it reaches b. */
    Focal_Layer_setDim(&tree, root, 0.2f);
    Focal_Layer_setDim(&tree, a, 0.4f);
    Focal_Layer_maps(&tree, b, &frame, &content);
    CHECK(frame.dim == 133 && content.dim == 133);
    Focal_Layer_mapsBelow(&tree, b, 1.0f, 133, &frame, 0);
    CHECK(frame.dim == 133);
    Focal_Layer_frameMap(&tree, other, &frame);
    CHECK(frame.dim == 51);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(layers[b].draw.drawn_dim == 133 && layers[other].draw.drawn_dim == 51);

    /* A change damages the layer's box and its descendants', and nothing
     * else; put back before a draw, nothing. */
    CHECK(damage_at(200, 200, out, 4) == 0);
    Focal_Layer_setDim(&tree, a, 0.3f);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 10, 20, 110, 70));
    Focal_Layer_setDim(&tree, a, 0.4f);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

/* A changed layer that covers the screen is all the damage there can be:
 * the walk ends without its descendants. */
UTEST(layer_tree, damage_stops_when_the_screen_is_covered)
{
    check_result = utest_result;
    uint16_t root, page, a;
    unsigned int steps = 0, walked;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    page = add_layer(root, 2, 0, 0, 0, 200, 200);
    a = add_layer(page, 3, 0, 10, 20, 100, 50);
    (void)add_layer(a, 4, 0, 5, 6, 30, 30);
    Focal_LayerTree_drawn(&tree, 200, 200);
    tree.map_steps = &steps;
    Focal_Layer_setDim(&tree, a, 0.5f);
    CHECK(damage_at(200, 200, out, 4) == 1 && is_damage(out[0], 10, 20, 110, 70));
    walked = steps;
    Focal_LayerTree_drawn(&tree, 200, 200);

    steps = 0;
    Focal_Layer_setDim(&tree, page, 0.5f);
    CHECK(damage_at(200, 200, out, 4) == 1 && is_damage(out[0], 0, 0, 200, 200));
    CHECK(steps && steps < walked);
    tree.map_steps = 0;
}

UTEST(layer_tree, anchor_damage_on_scaled_axes)
{
    check_result = utest_result;
    struct Focal_LayerMap map;
    struct FM_Rect out[4];
    reset(LAYERS);
    uint16_t root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    uint16_t child = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setScale(&tree, root, 1, 1, 100, 100);
    CHECK(damage_at(200, 200, out, 4) == 0);
    CHECK(layers[root].model.anchor_x == 100 && layers[root].model.anchor_y == 100);
    Focal_Layer_frameMap(&tree, child, &map);
    CHECK(near(map.x, 10) && near(map.y, 10));
    /* The stored anchor takes effect when its axis is subsequently scaled. */
    Focal_Layer_setScale(&tree, root, 0.5f, 1, 100, 100);
    CHECK(damage_at(200, 200, out, 4) != 0);
    Focal_Layer_frameMap(&tree, child, &map);
    CHECK(near(map.x, 55) && near(map.y, 10));
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setScale(&tree, root, 0.5f, 1, 100, 50);
    CHECK(damage_at(200, 200, out, 4) == 0);
    Focal_Layer_setScale(&tree, root, 0.5f, 1, 50, 50);
    CHECK(damage_at(200, 200, out, 4) != 0);
}

UTEST(layer_tree, damage_property_change)
{
    check_result = utest_result;
    uint16_t root, x, added;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);

    Focal_Layer_setFrame(&tree, x, 30, 30, 20, 20);
    CHECK(damage_at(200, 200, out, 4) == 2);
    CHECK(is_damage(out[0], 10, 10, 30, 30));
    CHECK(is_damage(out[1], 30, 30, 50, 50));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[x].draw.drawn_box, 30, 30, 50, 50));
    CHECK(damage_at(200, 200, out, 4) == 0);

    /* A new layer damages its box once it has one. */
    added = add_layer(root, 3, 0, 60, 60, 10, 10);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 60, 60, 70, 70));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(added == 2);
}

UTEST(layer_tree, damage_content_change)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_Layer_setHalo(&tree, x, 2.0f);
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* A whole-content change repaints the layer's box, halo included. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_SHADOW, 0, 0, 8, 8));
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 8, 8, 32, 32));
}

UTEST(layer_tree, damage_in_place_change)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 720, 480);
    /* A screen-sized layer, as the REC display that draws stock's items. */
    x = add_layer(root, 2, 0, 0, 0, 720, 480);
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 205 * 8, 436 * 8, 14 * 8, 30 * 8));
    Focal_LayerTree_drawn(&tree, 720, 480);

    /* One glyph of a value changes: only its box, a pixel around it. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 205 * 8, 436 * 8, 14 * 8, 30 * 8 + 1));
    CHECK(damage_at(720, 480, out, 4) == 1);
    CHECK(is_damage(out[0], 204, 435, 220, 468));
    Focal_LayerTree_drawn(&tree, 720, 480);

    /* Moved within the list's place: the old and the new boxes. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 100 * 8, 10 * 8, 8 * 8, 8 * 8));
    CHECK(damage_at(720, 480, out, 4) == 2);
    CHECK(is_damage(out[0], 204, 435, 220, 468) && is_damage(out[1], 99, 9, 109, 19));
    Focal_LayerTree_drawn(&tree, 720, 480);

    /* A custom drawer may paint outside its box: the whole layer. */
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_CUSTOM, 100 * 8, 10 * 8, 8 * 8, 8 * 8));
    CHECK(damage_at(720, 480, out, 4) == 1);
    CHECK(is_damage(out[0], 0, 0, 720, 480));
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 100 * 8, 10 * 8, 8 * 8, 8 * 8));
    Focal_LayerTree_drawn(&tree, 720, 480);

    /* An ancestor's filter can move pixels away from their items: the
     * whole layer. */
    Focal_Layer_setFilter(&tree, root, 1);
    Focal_LayerTree_drawn(&tree, 720, 480);
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_IMAGE, 100 * 8, 10 * 8, 8 * 8, 8 * 8 + 1));
    CHECK(damage_at(720, 480, out, 4) == 1);
    CHECK(is_damage(out[0], 0, 0, 720, 480));
}

UTEST(layer_tree, damage_needs_display_in_rect)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];
    int16_t rect[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 100, 100);
    Focal_Layer_setBoundsOrigin(&tree, x, 5, 5);
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* Content (5, 5) is the frame's top-left at (10, 10) on screen. */
    Focal_Layer_setContent(&tree, x, rect_content(1));
    rect[0] = 5; rect[1] = 5; rect[2] = 15; rect[3] = 15;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 10, 10, 20, 20));
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* Two rectangles stay two rectangles. */
    Focal_Layer_setContent(&tree, x, rect_content(1));
    rect[0] = 10; rect[1] = 10; rect[2] = 15; rect[3] = 15;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    rect[0] = 30; rect[1] = 30; rect[2] = 35; rect[3] = 35;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    CHECK(damage_at(200, 200, out, 4) == 2);
    CHECK(is_damage(out[0], 15, 15, 20, 20));
    CHECK(is_damage(out[1], 35, 35, 40, 40));
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* A third merges the two that are nearest. */
    Focal_Layer_setContent(&tree, x, rect_content(1));
    rect[0] = 10; rect[1] = 10; rect[2] = 15; rect[3] = 15;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    rect[0] = 30; rect[1] = 30; rect[2] = 35; rect[3] = 35;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    /* The two old ones are as far apart as the new one is: the first pair
     * joins. */
    rect[0] = 50; rect[1] = 50; rect[2] = 55; rect[3] = 55;
    Focal_Layer_needsDisplayInRect(&tree, x, rect);
    CHECK(layers[x].draw.dirty_count == 2);
    CHECK(damage_at(200, 200, out, 4) == 2);
    CHECK(is_damage(out[0], 15, 15, 40, 40) && is_damage(out[1], 55, 55, 60, 60));
    Focal_LayerTree_drawn(&tree, 200, 200);
}

/* A page whose dimming goes while its sublayers stay: nothing in the page's
 * own list paints any more, and what it painted must still go. */
UTEST(layer_tree, damage_when_the_last_painting_item_goes)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 100, 100);
    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_RECT, 0, 0, 800, 800));
    Focal_LayerTree_drawn(&tree, 200, 200);

    Focal_Layer_setContent(&tree, x, item_content(FOCAL_DL_HIT, 0, 0, 800, 800));
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 10, 10, 110, 110));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

UTEST(layer_tree, damage_inherited_by_descendants)
{
    check_result = utest_result;
    uint16_t root, parent, child;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    /* The parent paints nothing but places its child. */
    parent = add_layer(root, 2, 0, 0, 0, 0, 0);
    child = add_layer(parent, 3, 0, 10, 10, 20, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);

    Focal_Layer_setPosition(&tree, parent, 5, 0);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 10, 10, 35, 30));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[child].draw.drawn_box, 15, 10, 35, 30));
}

UTEST(layer_tree, damage_transparent_and_hidden)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_Layer_setOpacity(&tree, x, 0.0f);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(layers[x].draw.drawn_box[2] <= layers[x].draw.drawn_box[0]);

    /* Transparent to transparent damages nothing. */
    Focal_Layer_setFrame(&tree, x, 30, 30, 20, 20);
    CHECK(damage_at(200, 200, out, 4) == 0);

    /* Becoming visible damages the new box. */
    Focal_Layer_setOpacity(&tree, x, 0.5f);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 30, 30, 50, 50));
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* Hiding damages the box it was drawn at. */
    Focal_Layer_setFlags(&tree, x, FOCAL_LAYER_HIDDEN);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 30, 30, 50, 50));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

UTEST(layer_tree, damage_capacity_merge)
{
    check_result = utest_result;
    uint16_t root, x1, x2;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x1 = add_layer(root, 2, 0, 0, 0, 10, 10);
    x2 = add_layer(root, 3, 0, 50, 0, 10, 10);
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setFrame(&tree, x1, 20, 0, 10, 10);
    Focal_Layer_setFrame(&tree, x2, 70, 0, 10, 10);

    /* Four disjoint rectangles fit in four slots. */
    CHECK(damage_at(200, 200, out, 4) == 4);
    CHECK(is_damage(out[0], 0, 0, 10, 10));
    CHECK(is_damage(out[1], 20, 0, 30, 10));
    CHECK(is_damage(out[2], 50, 0, 60, 10));
    CHECK(is_damage(out[3], 70, 0, 80, 10));

    /* One slot holds their bounding rectangle. */
    CHECK(damage_at(200, 200, out, 1) == 1);
    CHECK(is_damage(out[0], 0, 0, 80, 10));
}

UTEST(layer_tree, damage_clipped_to_masks)
{
    check_result = utest_result;
    uint16_t root, scroll, content;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    scroll = add_layer(root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS, 0, 0, 100, 100);
    content = add_layer(scroll, 3, 0, 50, 50, 100, 100);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[content].draw.drawn_box, 50, 50, 100, 100));

    /* Moved wholly outside the mask, the layer's new box is empty. */
    Focal_Layer_setPosition(&tree, content, -150, -150);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 50, 50, 100, 100));
}

UTEST(layer_tree, content_scrolled_under_a_mask_it_fills_damages)
{
    check_result = utest_result;
    uint16_t root, scroll, content;
    struct FM_Rect out[4];

    reset(LAYERS);
    /* A scroll view's content, taller than its viewport, fills the mask
     * whatever its offset, so its clipped box never changes. */
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    scroll = add_layer(root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS, 0, 0, 100, 100);
    content = add_layer(scroll, 3, 0, 0, 0, 100, 300);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);

    Focal_Layer_setBoundsOrigin(&tree, content, 0, 40);
    CHECK(is_rect(layers[content].draw.drawn_box, 0, 0, 100, 100));
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 0, 0, 100, 100));

    /* Scrolled and put back within one frame, it shows what it showed. */
    Focal_Layer_setBoundsOrigin(&tree, content, 0, 0);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

UTEST(layer_tree, drawn_clears_marks)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_Layer_setPosition(&tree, x, 20, 20);
    Focal_Layer_setContent(&tree, x, rect_content(1));
    Focal_LayerTree_drawn(&tree, 200, 200);

    CHECK(layers[root].draw.changes == 0);
    CHECK(layers[x].draw.changes == 0);
    CHECK(layers[x].draw.dirty_count == 0);
    CHECK(is_rect(layers[x].draw.drawn_box, 30, 30, 50, 50));
    CHECK(near(layers[x].draw.drawn_opacity, 1.0f));
    CHECK(damage_at(200, 200, out, 4) == 0);
}

/* A frame that moved a layer and put it back has no damage: the renderer
 * builds no batch for it and records it with drawnUnchanged, which clears the
 * marks without moving what the layers drew. */
UTEST(layer_tree, unchanged_frame_clears_marks)
{
    check_result = utest_result;
    uint16_t root, x;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    x = add_layer(root, 2, 0, 10, 10, 20, 20);
    Focal_Layer_setContent(&tree, x, rect_content(1));
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setPosition(&tree, x, 30, 30);
    Focal_Layer_setPosition(&tree, x, 0, 0);
    CHECK(layers[x].draw.changes != 0);
    CHECK(damage_at(200, 200, out, 4) == 0);
    Focal_LayerTree_drawnUnchanged(&tree);
    CHECK(layers[root].draw.changes == 0 && layers[x].draw.changes == 0);
    CHECK(is_rect(layers[x].draw.drawn_box, 10, 10, 30, 30));
    CHECK(damage_at(200, 200, out, 4) == 0);
    /* The next real move damages its old and new boxes. */
    Focal_Layer_setPosition(&tree, x, 40, 0);
    CHECK(damage_at(200, 200, out, 4) == 2);
}

UTEST(layer_tree, hit_through_scrolled_masked_parent)
{
    check_result = utest_result;
    uint16_t root, scroll, content, b1, b2, b3;
    float local_x = -1.0f, local_y = -1.0f;

    reset(LAYERS);
    /* The scroll view shows screen y 0..100 and is scrolled down 50. Its
     * content's item at content y 100 is on screen at y 50. */
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    scroll = add_layer(root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS, 0, 0, 100, 100);
    Focal_Layer_setBoundsOrigin(&tree, scroll, 0, 50);
    content = add_layer(scroll, 3, 0, 0, 0, 100, 300);
    b1 = add_layer(content, 4, FOCAL_LAYER_INTERACTIVE, 10, 100, 50, 20);
    b3 = add_layer(content, 5, FOCAL_LAYER_INTERACTIVE, 10, 100, 50, 20);
    add_layer(content, 6, 0, 10, 100, 50, 20);
    b2 = add_layer(content, 7, FOCAL_LAYER_INTERACTIVE, 10, 200, 50, 20);
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* Topmost wins: b4 is not interactive, so b3 is the hit. */
    CHECK(Focal_Layer_hitTest(&tree, 20, 60, &local_x, &local_y) == b3);
    CHECK(near(local_x, 10.0f) && near(local_y, 10.0f));

    /* Hidden layers are skipped, and so is the next non-interactive one. */
    Focal_Layer_setFlags(&tree, b3, FOCAL_LAYER_HIDDEN | FOCAL_LAYER_INTERACTIVE);
    CHECK(Focal_Layer_hitTest(&tree, 20, 60, &local_x, &local_y) == b1);
    Focal_Layer_setFlags(&tree, b1, FOCAL_LAYER_HIDDEN | FOCAL_LAYER_INTERACTIVE);
    CHECK(Focal_Layer_hitTest(&tree, 20, 60, &local_x, &local_y) == FOCAL_LAYER_NONE);
    Focal_Layer_setFlags(&tree, b1, FOCAL_LAYER_INTERACTIVE);
    Focal_Layer_setFlags(&tree, b3, FOCAL_LAYER_INTERACTIVE);

    /* b2 lies below the scroll view's mask at screen y 150. */
    CHECK(Focal_Layer_hitTest(&tree, 20, 160, &local_x, &local_y) == FOCAL_LAYER_NONE);
    Focal_Layer_setFlags(&tree, scroll, 0);
    CHECK(Focal_Layer_hitTest(&tree, 20, 160, &local_x, &local_y) == b2);
    Focal_Layer_setFlags(&tree, scroll, FOCAL_LAYER_MASKS_TO_BOUNDS);

    /* A transparent ancestor passes no touches. */
    Focal_Layer_setOpacity(&tree, content, 0.0f);
    CHECK(Focal_Layer_hitTest(&tree, 20, 60, &local_x, &local_y) == FOCAL_LAYER_NONE);
    Focal_Layer_setOpacity(&tree, content, 1.0f);

    /* At the top the items sit below the viewport, so the mask hides them. */
    Focal_Layer_setBoundsOrigin(&tree, scroll, 0, 0);
    CHECK(Focal_Layer_hitTest(&tree, 20, 60, &local_x, &local_y) == FOCAL_LAYER_NONE);
    CHECK(Focal_Layer_hitTest(&tree, 20, 110, &local_x, &local_y) == FOCAL_LAYER_NONE);

    /* Scrolled to 30, the items show at y 70..90 with content y 100..120. */
    Focal_Layer_setBoundsOrigin(&tree, scroll, 0, 30);
    CHECK(Focal_Layer_hitTest(&tree, 20, 80, &local_x, &local_y) == b3);
    CHECK(near(local_x, 10.0f) && near(local_y, 10.0f));
    Focal_Layer_setBoundsOrigin(&tree, scroll, 0, 50);

    /* The point outside every interactive layer hits nothing. */
    CHECK(Focal_Layer_hitTest(&tree, 80, 30, &local_x, &local_y) == FOCAL_LAYER_NONE);
}

UTEST(layer_tree, hit_region_last_match)
{
    check_result = utest_result;
    uint16_t root, layer;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {0, 0, 0, 0};
    struct Focal_DLItem *item;

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    layer = add_layer(root, 2, FOCAL_LAYER_INTERACTIVE, 0, 0, 50, 50);

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_HIT);
    CHECK(item != 0);
    if (item) { item->x = 0; item->y = 0; item->w = 160; item->h = 160; item->arg = 7; }
    item = Focal_DL_write(&writer, FOCAL_DL_RECT);
    CHECK(item != 0);
    if (item) { item->x = 0; item->y = 0; item->w = 800; item->h = 800; item->arg = 99; }
    item = Focal_DL_write(&writer, FOCAL_DL_HIT);
    CHECK(item != 0);
    if (item) { item->x = 40; item->y = 40; item->w = 80; item->h = 80; item->arg = 8; }
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    Focal_Layer_setContent(&tree, layer, span);

    CHECK(Focal_Layer_hitRegion(&tree, layer, 10.0f, 10.0f) == 8);
    CHECK(Focal_Layer_hitRegion(&tree, layer, 2.0f, 2.0f) == 7);
    CHECK(Focal_Layer_hitRegion(&tree, layer, 25.0f, 25.0f) == 0);
    CHECK(Focal_Layer_hitRegion(&tree, layer, 19.0f, 19.0f) == 7);
    CHECK(Focal_Layer_hitRegion(&tree, layer, 20.0f, 20.0f) == 0);
}

/* A layer whose content draws nothing (only a hit region) damages nothing,
 * added or moved. */
UTEST(layer_tree, damage_skips_layers_that_draw_nothing)
{
    check_result = utest_result;
    uint16_t root, layer;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {0, 0, 0, 0};
    struct Focal_DLItem *item;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    Focal_LayerTree_drawn(&tree, 200, 200);
    layer = Focal_Layer_add(&tree, root, 2, FOCAL_LAYER_INTERACTIVE);
    Focal_Layer_setFrame(&tree, layer, 0, 0, 200, 200);
    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_HIT);
    CHECK(item != 0);
    if (item) { item->w = 1600; item->h = 1600; item->arg = 7; }
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    Focal_Layer_setContent(&tree, layer, span);
    CHECK(damage_at(200, 200, out, 4) == 0);
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setPosition(&tree, layer, 20, 0);
    CHECK(damage_at(200, 200, out, 4) == 0);
    CHECK(Focal_Layer_hitRegion(&tree, layer, 10.0f, 10.0f) == 7);
}

UTEST(layer_tree, hit_inline_sublayer_order)
{
    check_result = utest_result;
    uint16_t root, parent, inline_a, inline_b, hosted;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span = {0, 0, 0, 0};
    struct Focal_DLItem *item;
    float local_x = 0.0f, local_y = 0.0f;

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    parent = add_layer(root, 2, 0, 0, 0, 100, 100);
    inline_a = add_layer(parent, 3, FOCAL_LAYER_INLINE | FOCAL_LAYER_INTERACTIVE, 0, 0, 50, 50);
    inline_b = add_layer(parent, 4, FOCAL_LAYER_INLINE | FOCAL_LAYER_INTERACTIVE, 0, 0, 50, 50);
    hosted = add_layer(parent, 5, FOCAL_LAYER_INTERACTIVE, 0, 0, 50, 50);

    /* Items draw inline sublayers in their order: b after a, so b is on top
     * of a, and the hosted layer is on top of both. */
    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_SUBLAYER);
    CHECK(item != 0);
    if (item) item->arg = inline_a;
    item = Focal_DL_write(&writer, FOCAL_DL_SUBLAYER);
    CHECK(item != 0);
    if (item) item->arg = inline_b;
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    Focal_Layer_setContent(&tree, parent, span);

    CHECK(Focal_Layer_hitTest(&tree, 10, 10, &local_x, &local_y) == hosted);
    Focal_Layer_remove(&tree, hosted);
    CHECK(Focal_Layer_hitTest(&tree, 10, 10, &local_x, &local_y) == inline_b);

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_SUBLAYER);
    CHECK(item != 0);
    if (item) item->arg = inline_b;
    item = Focal_DL_write(&writer, FOCAL_DL_SUBLAYER);
    CHECK(item != 0);
    if (item) item->arg = inline_a;
    CHECK(Focal_DLWriter_end(&writer, &span) == 0);
    Focal_Layer_setContent(&tree, parent, span);
    CHECK(Focal_Layer_hitTest(&tree, 10, 10, &local_x, &local_y) == inline_a);
}

UTEST(layer_tree, compact_keeps_content)
{
    check_result = utest_result;
    uint16_t root, a, b, c;
    struct Focal_DLWriter writer;
    struct Focal_DLSpan span_a, span_b, span_c, span_a2;
    struct Focal_DLItem *item;

    reset(LAYERS);
    Focal_LayerTree_compact(&tree);
    CHECK(arena.items_used == 0);

    /* Layers without content, so the arena holds only the spans below. */
    root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    a = Focal_Layer_add(&tree, root, 2, 0);
    b = Focal_Layer_add(&tree, root, 3, 0);
    c = Focal_Layer_add(&tree, root, 4, 0);

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT); if (item) item->x = 1;
    CHECK(Focal_DL_writeText(&writer, "hello", 5) != 0);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT); if (item) item->x = 2;
    CHECK(Focal_DLWriter_end(&writer, &span_a) == 0);
    Focal_Layer_setContent(&tree, a, span_a);

    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeText(&writer, "world!", 6) != 0);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT); if (item) item->x = 3;
    CHECK(Focal_DLWriter_end(&writer, &span_b) == 0);
    Focal_Layer_setContent(&tree, b, span_b);

    Focal_DLWriter_begin(&writer, &arena);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT); if (item) item->x = 9;
    CHECK(Focal_DLWriter_end(&writer, &span_c) == 0);
    Focal_Layer_setContent(&tree, c, span_c);

    /* Replacing a's content leaves its first span as a hole. */
    Focal_DLWriter_begin(&writer, &arena);
    CHECK(Focal_DL_writeText(&writer, "hi", 2) != 0);
    item = Focal_DL_write(&writer, FOCAL_DL_RECT); if (item) item->x = 4;
    CHECK(Focal_DLWriter_end(&writer, &span_a2) == 0);
    Focal_Layer_setContent(&tree, a, span_a2);

    /* Removing c leaves its span as a hole too. */
    Focal_Layer_remove(&tree, c);
    /* Each text is followed by its glyph run. */
#define TEXT(n) ((n) + FOCAL_DL_RUN_BYTES(n))
    CHECK(arena.items_used == 8);
    CHECK(arena.text_used == TEXT(5) + TEXT(6) + TEXT(2));

    Focal_LayerTree_compact(&tree);
    CHECK(arena.items_used == 4);
    CHECK(arena.text_used == TEXT(6) + TEXT(2));

    CHECK(layers[a].model.content.count == 2);
    CHECK(layers[a].model.content.text_bytes == TEXT(2));
    CHECK(arena.items[layers[a].model.content.first].op == FOCAL_DL_TEXT);
    CHECK(FOCAL_DL_TEXT_LENGTH(arena.items[layers[a].model.content.first].arg) == 2);
    CHECK(memcmp(Focal_DL_text(&arena, &arena.items[layers[a].model.content.first]), "hi", 2) == 0);
    CHECK(arena.items[layers[a].model.content.first + 1].op == FOCAL_DL_RECT);
    CHECK(arena.items[layers[a].model.content.first + 1].x == 4);

    CHECK(layers[b].model.content.count == 2);
    CHECK(layers[b].model.content.text_bytes == TEXT(6));
#undef TEXT
    CHECK(arena.items[layers[b].model.content.first].op == FOCAL_DL_TEXT);
    CHECK(memcmp(Focal_DL_text(&arena, &arena.items[layers[b].model.content.first]), "world!", 6) == 0);
    CHECK(arena.items[layers[b].model.content.first + 1].x == 3);

    CHECK(layers[root].model.content.count == 0);
}

/* A frame may move a layer and put it back: the navigation and a
 * presentation both applying their pushes to one page do. Only the net state
 * the frame leaves damages, so moving the page out and back is no change. */
UTEST(layer_tree, a_move_put_back_damages_nothing)
{
    check_result = utest_result;
    uint16_t root, page, row;
    struct FM_Rect out[8];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    page = add_layer(root, 2, 0, 0, 0, 200, 200);
    row = add_layer(page, 3, 0, 10, 10, 20, 20);
    Focal_Layer_setScale(&tree, page, 0.92f, 0.92f, 0, 0);
    Focal_Layer_setPosition(&tree, page, 0, 14.0f);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 8) == 0);

    Focal_Layer_setPosition(&tree, page, 0, 0);
    Focal_Layer_setScale(&tree, page, 1, 1, 0, 0);
    Focal_Layer_setScale(&tree, page, 0.92f, 0.92f, 0, 0);
    Focal_Layer_setPosition(&tree, page, 0, 14.0f);
    CHECK(layers[page].draw.changes & FOCAL_LAYER_CHANGED_PROPERTIES);
    CHECK(damage_at(200, 200, out, 8) == 0);

    /* A row that really moves still damages the box it left and its new one. */
    Focal_Layer_setFrame(&tree, row, 10, 60, 20, 20);
    CHECK(damage_at(200, 200, out, 8) == 2);
}

/* Scrolling a painting layer via bounds_origin (or shifting a clipped painting
 * layer inside its mask) changes the pixels drawn inside its clipped screen box
 * even though the clipped frame box itself did not change. */
UTEST(layer_tree, bounds_origin_and_clipped_move_damage_painting_layer)
{
    check_result = utest_result;
    uint16_t root, scroll, content, empty;
    struct FM_Rect out[4];

    reset(LAYERS);
    root = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    scroll = Focal_Layer_add(&tree, root, 2, FOCAL_LAYER_MASKS_TO_BOUNDS);
    Focal_Layer_setFrame(&tree, scroll, 20, 30, 100, 80);
    content = add_layer(scroll, 3, 0, 0, 0, 100, 300);
    empty = Focal_Layer_add(&tree, root, 4, 0);
    Focal_Layer_setFrame(&tree, empty, 0, 0, 50, 50);
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[content].draw.drawn_box, 20, 30, 120, 110));
    CHECK(damage_at(200, 200, out, 4) == 0);

    /* Changing bounds_origin on a painting scroll content layer must damage
     * the clipped viewport even when its display list is unchanged. */
    Focal_Layer_setBoundsOrigin(&tree, content, 0.0f, 40.0f);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 20, 30, 120, 110));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(damage_at(200, 200, out, 4) == 0);

    /* Repeating the same bounds_origin damages nothing. */
    Focal_Layer_setBoundsOrigin(&tree, content, 0.0f, 40.0f);
    CHECK(damage_at(200, 200, out, 4) == 0);

    /* Changing bounds_origin on a masking ancestor also damages a clipped
     * painting child whose clipped frame box stays identical. */
    Focal_Layer_setBoundsOrigin(&tree, scroll, 0.0f, 25.0f);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 20, 30, 120, 110));
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* Moving a clipped painting layer via position within its mask damages it
     * even though its clipped box remains [20, 30, 120, 110]. */
    Focal_Layer_setPosition(&tree, content, 0.0f, -15.0f);
    CHECK(damage_at(200, 200, out, 4) == 1);
    CHECK(is_damage(out[0], 20, 30, 120, 110));
    Focal_LayerTree_drawn(&tree, 200, 200);

    /* A non-painting layer changing bounds_origin damages nothing itself. */
    Focal_Layer_setBoundsOrigin(&tree, empty, 0.0f, 10.0f);
    CHECK(damage_at(200, 200, out, 4) == 0);
}

/* Damage and the drawn record carry each layer's chain (masks, opacity,
 * hidden, moved) down the walk, as reading each layer's ancestors gives,
 * also past the depth the walk holds. */
UTEST(layer_tree, chain_walk_matches_ancestors_past_its_depth)
{
    check_result = utest_result;
    enum { CHAIN = 20 };
    uint16_t chain[CHAIN + 1];
    struct FM_Rect out[8];
    struct Focal_LayerMap map;
    unsigned int count, i;

    reset(LAYERS);
    chain[0] = add_layer(FOCAL_LAYER_NONE, 1, 0, 0, 0, 200, 200);
    /* Layer k is at (k, k) on screen, 100 square; 2 and 18 mask. */
    for (i = 1; i <= CHAIN; ++i)
        chain[i] = add_layer(chain[i - 1], 10 + i,
                             i == 2 || i == 18 ? FOCAL_LAYER_MASKS_TO_BOUNDS : 0,
                             1, 1, 100, 100);
    Focal_Layer_setOpacity(&tree, chain[5], 0.5f);
    Focal_Layer_setOpacity(&tree, chain[17], 0.3f);
    Focal_Layer_setOpacity(&tree, chain[19], 0.7f);
    Focal_LayerTree_drawn(&tree, 200, 200);

    CHECK(is_rect(layers[chain[1]].draw.drawn_box, 1, 1, 101, 101));
    CHECK(is_rect(layers[chain[10]].draw.drawn_box, 10, 10, 102, 102));
    CHECK(is_rect(layers[chain[16]].draw.drawn_box, 16, 16, 102, 102));
    CHECK(is_rect(layers[chain[19]].draw.drawn_box, 19, 19, 102, 102));
    CHECK(is_rect(layers[chain[20]].draw.drawn_box, 20, 20, 102, 102));
    for (i = 0; i <= CHAIN; ++i) {
        float parent_opacity = i ? layers[chain[i - 1]].draw.drawn_opacity : 1.0f;
        struct Focal_LayerMap below;
        Focal_Layer_maps(&tree, chain[i], &map, 0);
        Focal_Layer_mapsBelow(&tree, chain[i], parent_opacity, 0, &below, 0);
        CHECK(layers[chain[i]].draw.drawn_opacity == map.opacity);
        CHECK(below.opacity == map.opacity && below.x == map.x && below.y == map.y);
    }
    CHECK(near(layers[chain[20]].draw.drawn_opacity, 0.5f * 0.3f * 0.7f));

    /* Hiding 17 hides its subtree: the damage is 17's box, which holds
     * the boxes below it. */
    Focal_Layer_setFlags(&tree, chain[17], FOCAL_LAYER_HIDDEN);
    count = damage_at(200, 200, out, 8);
    CHECK(count >= 1);
    CHECK(FM_Rect_equal(FM_Rects_bounds(out, count), (struct FM_Rect){17, 17, 102, 102}));
    Focal_LayerTree_drawn(&tree, 200, 200);
    CHECK(is_rect(layers[chain[16]].draw.drawn_box, 16, 16, 102, 102));
    CHECK(is_rect(layers[chain[17]].draw.drawn_box, 0, 0, 0, 0));
    CHECK(is_rect(layers[chain[20]].draw.drawn_box, 0, 0, 0, 0));

    /* Moving 18, below the walk's depth, damages its subtree's old and new
     * boxes once 17 shows again. */
    Focal_Layer_setFlags(&tree, chain[17], 0);
    Focal_LayerTree_drawn(&tree, 200, 200);
    Focal_Layer_setPosition(&tree, chain[18], 3, 0);
    count = damage_at(200, 200, out, 8);
    CHECK(count >= 1);
    CHECK(FM_Rect_equal(FM_Rects_bounds(out, count), (struct FM_Rect){18, 18, 102, 102}));
}

UTEST_MAIN()
