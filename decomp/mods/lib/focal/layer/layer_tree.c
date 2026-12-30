/* The compositor's layer tree: properties, change marks, damage and hit
 * testing. The contract is in include/focal_layer_tree.h. Each layer stores
 * its content map, composed top down from its parent's when it or an
 * ancestor changed, and nothing here allocates. */
#include "focal_layer_tree.h"
#include "focal_display_list.h"
#include "fm_rect.h"

#include <string.h>

static const struct Focal_LayerMap identity_map = {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0};
static const struct Focal_LayerPlacement identity_placement = {1.0f, 1.0f, 0.0f, 0.0f};

/* Screen edges: a leading edge rounds down and a trailing edge rounds up,
 * and both clip to [0, limit]. */
static int leading_edge(float value, int limit)
{
    if (value <= 0.0f) return 0;
    if (value >= (float)limit) return limit;
    return (int)value;
}

static int trailing_edge(float value, int limit)
{
    int whole;
    if (value <= 0.0f) return 0;
    if (value >= (float)limit) return limit;
    whole = (int)value;
    return (float)whole < value ? whole + 1 : whole;
}

/* The screen rectangle that the local rectangle [x0, x1) x [y0, y1) covers
 * under `map`, rounded outward and clipped to the width x height screen. */
static struct FM_Rect screen_rect(const struct Focal_LayerMap *map,
                               float x0, float y0, float x1, float y1,
                               int width, int height)
{
    struct FM_Rect r = {0, 0, 0, 0};
    float left = map->scale_x * x0 + map->x;
    float right = map->scale_x * x1 + map->x;
    float top = map->scale_y * y0 + map->y;
    float bottom = map->scale_y * y1 + map->y;
    float swap;
    if (left > right) {
        swap = left;
        left = right;
        right = swap;
    }
    if (top > bottom) {
        swap = top;
        top = bottom;
        bottom = swap;
    }
    if (!(left < right && top < bottom)) return r;
    r.left = leading_edge(left, width);
    r.top = leading_edge(top, height);
    r.right = trailing_edge(right, width);
    r.bottom = trailing_edge(bottom, height);
    return r;
}

/* One step of a layer's map: the map of its content (with its own bounds
 * origin, when `own_origin` is set) or of its frame (its top-left at 0,0),
 * under its parent's content map. A point p of the layer's content lies at
 * frame + anchor * (1 - scale) + position + scale * (p - bounds_origin) in
 * its parent's content. */
static void compose_step(const struct Focal_LayerPlacement *parent,
                         const struct Focal_Layer *layer, int own_origin,
                         struct Focal_LayerPlacement *map)
{
    float sx = layer->model.scale_x, sy = layer->model.scale_y;
    float x = layer->model.frame_x + layer->model.anchor_x - sx * layer->model.anchor_x +
        layer->model.position_x;
    float y = layer->model.frame_y + layer->model.anchor_y - sy * layer->model.anchor_y +
        layer->model.position_y;
    if (own_origin) {
        x -= sx * layer->model.bounds_origin_x;
        y -= sy * layer->model.bounds_origin_y;
    }
    map->x = parent->x + parent->scale_x * x;
    map->y = parent->y + parent->scale_y * y;
    map->scale_x = parent->scale_x * sx;
    map->scale_y = parent->scale_y * sy;
}

/* The content placement a layer's own composes onto: its parent's stored
 * one, or the screen's for the root. */
static const struct Focal_LayerPlacement *parent_map(const struct Focal_LayerTree *tree,
                                                     uint16_t index)
{
    uint16_t parent = tree->layers[index].model.parent;
    return parent == FOCAL_LAYER_NONE ? &identity_placement : &tree->layers[parent].draw.map;
}

/* What a layer's colors go through: its own opacity and dim composed with
 * every ancestor's. */
struct shade {
    float opacity;
    unsigned int dim;
};

/* The shade of `layer` below its parent's: the light each dim leaves
 * multiplies, rounded to a 255th. */
static struct shade shade_step(struct shade parent, const struct Focal_Layer *layer)
{
    parent.opacity *= layer->model.opacity;
    if (layer->model.dim)
        parent.dim = 255u - ((255u - parent.dim) * (255u - layer->model.dim) + 127u) / 255u;
    return parent;
}

/* Composed top down, root first, as a walk that carries its parent's shade
 * composes it, so both give the same one. */
static struct shade composed_shade(const struct Focal_LayerTree *tree, uint16_t index,
                                   unsigned int depth)
{
    if (index >= tree->capacity || depth > tree->capacity) return (struct shade){1.0f, 0};
    return shade_step(composed_shade(tree, tree->layers[index].model.parent, depth + 1),
                      &tree->layers[index]);
}

static void to_map(const struct Focal_LayerPlacement *placement, struct shade shade,
                   struct Focal_LayerMap *map)
{
    map->scale_x = placement->scale_x;
    map->scale_y = placement->scale_y;
    map->x = placement->x;
    map->y = placement->y;
    map->opacity = shade.opacity;
    map->dim = shade.dim;
}

/* Mark a layer's map stale after a change to its own transform, position,
 * bounds origin or parent, and its ancestors as having a stale
 * descendant. An ancestor already marked has its own ancestors marked. */
static void map_changed(struct Focal_LayerTree *tree, uint16_t index)
{
    struct Focal_Layer *layers = tree->layers;
    layers[index].draw.map_state |= FOCAL_LAYER_MAP_STALE;
    for (index = layers[index].model.parent;
         index != FOCAL_LAYER_NONE &&
         !(layers[index].draw.map_state & FOCAL_LAYER_MAP_STALE_BELOW);
         index = layers[index].model.parent)
        layers[index].draw.map_state |= FOCAL_LAYER_MAP_STALE_BELOW;
}

static uint16_t preorder_next(const struct Focal_LayerTree *tree, uint16_t index);
static uint16_t preorder_skip(const struct Focal_LayerTree *tree, uint16_t index);

/* Compose every stale map, top down in tree order: a stale layer composes
 * from its parent's map and marks its children stale, and subtrees with
 * nothing stale are skipped. The stored maps are the draw part's, so readers
 * of a const tree compose them. */
static void compose_stale(const struct Focal_LayerTree *tree)
{
    struct Focal_Layer *layers = tree->layers;
    unsigned int steps = 0;
    uint16_t index = 0;

    if (!tree->count || !layers[0].draw.map_state) return;
    while (index != FOCAL_LAYER_NONE) {
        struct Focal_Layer *layer = &layers[index];
        unsigned int state = layer->draw.map_state;
        uint16_t child;
        if (!state) {
            index = preorder_skip(tree, index);
            continue;
        }
        layer->draw.map_state = 0;
        if (state & FOCAL_LAYER_MAP_STALE) {
            compose_step(parent_map(tree, index), layer, 1, &layer->draw.map);
            ++steps;
            for (child = layer->model.first_child; child != FOCAL_LAYER_NONE;
                 child = layers[child].model.next_sibling)
                layers[child].draw.map_state |= FOCAL_LAYER_MAP_STALE;
        }
        index = preorder_next(tree, index);
    }
    if (tree->map_steps) *tree->map_steps += steps;
}

/* A layer's frame map and content map, either of which may be null: the
 * content map is stored, and the frame map is one step from its parent's.
 * `shade` is the layer's composed one. */
static void shaded_maps(const struct Focal_LayerTree *tree, uint16_t index, struct shade shade,
                        struct Focal_LayerMap *frame, struct Focal_LayerMap *content)
{
    if (frame) {
        struct Focal_LayerPlacement placement;
        compose_step(parent_map(tree, index), &tree->layers[index], 0, &placement);
        to_map(&placement, shade, frame);
        if (tree->map_steps) ++*tree->map_steps;
    }
    if (content) to_map(&tree->layers[index].draw.map, shade, content);
}

static void read_maps(const struct Focal_LayerTree *tree, uint16_t index,
                      struct Focal_LayerMap *frame, struct Focal_LayerMap *content)
{
    if (index >= tree->capacity) {
        if (frame) *frame = identity_map;
        if (content) *content = identity_map;
        return;
    }
    compose_stale(tree);
    shaded_maps(tree, index, composed_shade(tree, index, 0), frame, content);
}

/* The next layer in pre-order (parent before children, children in order),
 * or FOCAL_LAYER_NONE after the last one. Only live layers are reachable. */
static uint16_t preorder_next(const struct Focal_LayerTree *tree, uint16_t index)
{
    if (tree->layers[index].model.first_child != FOCAL_LAYER_NONE)
        return tree->layers[index].model.first_child;
    return preorder_skip(tree, index);
}

/* The next layer in pre-order after `index` and its whole subtree. */
static uint16_t preorder_skip(const struct Focal_LayerTree *tree, uint16_t index)
{
    const struct Focal_Layer *layers = tree->layers;
    while (index != 0) {
        if (layers[index].model.next_sibling != FOCAL_LAYER_NONE)
            return layers[index].model.next_sibling;
        index = layers[index].model.parent;
    }
    return FOCAL_LAYER_NONE;
}

/* Whether `index` is a live layer: reachable from the root. */
static int is_live(const struct Focal_LayerTree *tree, uint16_t index)
{
    uint16_t live;
    if (index >= tree->count) return 0;
    for (live = 0; live != FOCAL_LAYER_NONE; live = preorder_next(tree, live))
        if (live == index) return 1;
    return 0;
}

/* Whether `index` or an ancestor has a filter. */
static int filtered_in_chain(const struct Focal_LayerTree *tree, uint16_t index)
{
    for (; index != FOCAL_LAYER_NONE; index = tree->layers[index].model.parent)
        if (tree->layers[index].model.filter) return 1;
    return 0;
}

/* A pre-order walk carries each layer's chain down from its parent instead
 * of walking every layer's ancestors again: its composed shade, whether it
 * or an ancestor is hidden or moved, and the screen box its ancestors' masks
 * leave it. A layer deeper than the walk holds composes its chain from its
 * ancestors. */
struct chain_level {
    uint16_t index;
    unsigned char hidden, moved;
    struct shade shade;
    int16_t mask[4];  /* left by its ancestors' masks */
    int16_t inner[4]; /* left to its children: `mask` and its own */
};

/* As deep as the batch draws (FOCAL_LAYER_GL_LAYER_DEPTH): 448 bytes of the
 * draw's stack. */
enum { CHAIN_DEPTH = 16 };

struct chain_walk {
    const struct Focal_LayerTree *tree;
    int width, height;
    unsigned int depth;
    struct chain_level levels[CHAIN_DEPTH];
};

static void chain_begin(struct chain_walk *walk, const struct Focal_LayerTree *tree,
                        int width, int height)
{
    walk->tree = tree;
    walk->width = width;
    walk->height = height;
    walk->depth = 0;
    compose_stale(tree);
}

/* The screen box its own mask leaves inside `mask`, for a masking layer. */
static struct FM_Rect own_mask(const struct chain_walk *walk, uint16_t index, struct shade shade,
                               struct FM_Rect mask)
{
    const struct Focal_Layer *layer = &walk->tree->layers[index];
    struct Focal_LayerMap frame;
    if (!(layer->model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS)) return mask;
    shaded_maps(walk->tree, index, shade, &frame, 0);
    return FM_Rect_intersect(mask, screen_rect(&frame, 0.0f, 0.0f, layer->model.width,
                                               layer->model.height, walk->width,
                                               walk->height));
}

/* `level` holds the chain of a layer's parent, its `inner` box included;
 * make it the layer's. */
static void chain_apply(const struct chain_walk *walk, uint16_t index, struct chain_level *level)
{
    const struct Focal_Layer *layer = &walk->tree->layers[index];
    level->index = index;
    level->hidden |= (layer->model.flags & FOCAL_LAYER_HIDDEN) != 0;
    /* Filter changes already invalidate their subtree's content at the
     * setter: only a change to layer properties moves unchanged descendants. */
    level->moved |= (layer->draw.changes & FOCAL_LAYER_CHANGED_PROPERTIES) != 0;
    level->shade = shade_step(level->shade, layer);
    memcpy(level->mask, level->inner, sizeof level->mask);
    FM_Rect_toBox(level->inner, own_mask(walk, index, level->shade,
                                         FM_Rect_fromBox(level->mask)));
}

/* The chain of `index` (the screen's for FOCAL_LAYER_NONE), composed from
 * its ancestors. */
static void chain_compose(const struct chain_walk *walk, uint16_t index,
                          struct chain_level *level)
{
    if (index == FOCAL_LAYER_NONE) {
        level->hidden = level->moved = 0;
        level->shade = (struct shade){1.0f, 0};
        FM_Rect_toBox(level->inner, (struct FM_Rect){0, 0, walk->width, walk->height});
        return;
    }
    chain_compose(walk, walk->tree->layers[index].model.parent, level);
    chain_apply(walk, index, level);
}

/* The chain of `index`, from its parent's when the walk holds it. */
static const struct chain_level *chain_enter(struct chain_walk *walk, uint16_t index,
                                             struct chain_level *scratch)
{
    const uint16_t parent = walk->tree->layers[index].model.parent;
    unsigned int depth = walk->depth;
    struct chain_level *level;
    while (depth && walk->levels[depth - 1].index != parent) --depth;
    if (depth || parent == FOCAL_LAYER_NONE) walk->depth = depth;
    level = walk->depth < CHAIN_DEPTH ? &walk->levels[walk->depth] : scratch;
    if (depth) *level = walk->levels[depth - 1];
    else chain_compose(walk, parent, level);
    chain_apply(walk, index, level);
    if (level != scratch) ++walk->depth;
    return level;
}

/* The screen box a layer paints now: its frame under its frame map `frame`,
 * grown by its halo, clipped to its ancestors' masks and to the screen.
 * Hidden and transparent layers, and layers whose content draws nothing,
 * paint nothing. */
static struct FM_Rect current_box(const struct chain_walk *walk, const struct chain_level *chain,
                                  const struct Focal_LayerMap *frame)
{
    const struct Focal_Layer *layer = &walk->tree->layers[chain->index];
    struct FM_Rect box;
    float halo = layer->model.halo;

    if (!layer->model.paints || chain->hidden || !(frame->opacity > 0.0f) ||
        !(layer->model.width > 0.0f && layer->model.height > 0.0f) ||
        !(layer->model.width + 2.0f * halo > 0.0f && layer->model.height + 2.0f * halo > 0.0f))
        return (struct FM_Rect){0, 0, 0, 0};
    box = FM_Rect_intersect(screen_rect(frame, -halo, -halo, layer->model.width + halo,
                                        layer->model.height + halo, walk->width, walk->height),
                            FM_Rect_fromBox(chain->mask));
    return FM_Rect_empty(box) ? (struct FM_Rect){0, 0, 0, 0} : box;
}

/* Join a removed layer's drawn box into the tree's removed box. */
static void join_removed(struct Focal_LayerTree *tree, struct FM_Rect drawn)
{
    struct FM_Rect removed = FM_Rect_fromBox(tree->removed_box);
    if (FM_Rect_empty(drawn)) return;
    FM_Rect_toBox(tree->removed_box,
                  FM_Rect_empty(removed) ? drawn : FM_Rect_join(removed, drawn));
}

/* Free a layer and its subtree: their drawn boxes join the removed box, and
 * their slots join the free list. */
static void free_subtree(struct Focal_LayerTree *tree, uint16_t index)
{
    struct Focal_Layer *layers = tree->layers;
    uint16_t child = layers[index].model.first_child;
    while (child != FOCAL_LAYER_NONE) {
        uint16_t next = layers[child].model.next_sibling;
        free_subtree(tree, child);
        child = next;
    }
    join_removed(tree, FM_Rect_fromBox(layers[index].draw.drawn_box));
    if (layers[index].model.filter && tree->filter_removed)
        tree->filter_removed(tree, layers[index].model.id, layers[index].model.filter);
    layers[index].model.filter = 0;
    /* A freed slot has no identity: nothing may find or own it by id. */
    layers[index].model.id = 0;
    layers[index].model.next_sibling = tree->free_list;
    tree->free_list = index;
}

/* Unlink `index` from the child list of `parent`. */
static void unlink_child(struct Focal_LayerTree *tree, uint16_t parent,
                         uint16_t index)
{
    uint16_t *link = &tree->layers[parent].model.first_child;
    while (*link != index) link = &tree->layers[*link].model.next_sibling;
    *link = tree->layers[index].model.next_sibling;
}

/* The child of `index`'s parent just before it, or FOCAL_LAYER_NONE. */
static uint16_t previous_sibling(const struct Focal_LayerTree *tree, uint16_t index)
{
    uint16_t previous = FOCAL_LAYER_NONE, child;
    for (child = tree->layers[tree->layers[index].model.parent].model.first_child;
         child != index && child != FOCAL_LAYER_NONE;
         child = tree->layers[child].model.next_sibling)
        previous = child;
    return previous;
}

static void mark(struct Focal_Layer *layer, unsigned int change)
{
    layer->draw.changes |= (uint16_t)change;
}

static struct Focal_Layer *layer_at(struct Focal_LayerTree *tree, uint16_t index)
{
    return index < tree->capacity ? &tree->layers[index] : 0;
}

static void content_changed(struct Focal_LayerTree *tree)
{
    if (!++tree->content_generation) ++tree->content_generation;
}

void Focal_LayerTree_init(struct Focal_LayerTree *tree, struct Focal_Layer *layers,
                         uint16_t capacity, struct Focal_DLArena *arena,
                         struct Focal_DLSpan **compact_spans)
{
    tree->layers = layers;
    tree->capacity = capacity;
    tree->count = 0;
    tree->free_list = FOCAL_LAYER_NONE;
    tree->arena = arena;
    tree->compact_spans = compact_spans;
    memset(tree->removed_box, 0, sizeof tree->removed_box);
    tree->find_slots = 0;
    tree->map_steps = 0;
    tree->filter_removed = 0;
    tree->content_generation = 1;
}

uint16_t Focal_Layer_add(struct Focal_LayerTree *tree, uint16_t parent,
                       uint32_t id, uint16_t flags)
{
    struct Focal_Layer *layer;
    uint16_t index;

    if (parent == FOCAL_LAYER_NONE) {
        if (tree->count) return FOCAL_LAYER_NONE;
    } else if (!tree->count || !is_live(tree, parent)) {
        return FOCAL_LAYER_NONE;
    }
    if (tree->free_list != FOCAL_LAYER_NONE) {
        index = tree->free_list;
        tree->free_list = tree->layers[index].model.next_sibling;
    } else if (tree->count < tree->capacity) {
        index = tree->count++;
    } else {
        return FOCAL_LAYER_NONE;
    }

    layer = &tree->layers[index];
    memset(layer, 0, sizeof *layer);
    layer->model.id = id;
    layer->model.parent = parent;
    layer->model.first_child = FOCAL_LAYER_NONE;
    layer->model.next_sibling = FOCAL_LAYER_NONE;
    layer->model.flags = flags;
    layer->draw.changes = FOCAL_LAYER_ADDED;
    layer->model.scale_x = 1.0f;
    layer->model.scale_y = 1.0f;
    layer->model.opacity = 1.0f;

    if (parent != FOCAL_LAYER_NONE) {
        uint16_t *link = &tree->layers[parent].model.first_child;
        while (*link != FOCAL_LAYER_NONE) link = &tree->layers[*link].model.next_sibling;
        *link = index;
    }
    map_changed(tree, index);
    return index;
}

void Focal_Layer_remove(struct Focal_LayerTree *tree, uint16_t index)
{
    if (!is_live(tree, index)) return;
    content_changed(tree);
    if (index == 0) {
        /* The root is the whole tree: removing it empties the table. */
        free_subtree(tree, 0);
        tree->count = 0;
        tree->free_list = FOCAL_LAYER_NONE;
        return;
    }
    unlink_child(tree, tree->layers[index].model.parent, index);
    free_subtree(tree, index);
}

void Focal_Layer_move(struct Focal_LayerTree *tree, uint16_t index,
                    uint16_t parent, uint16_t after)
{
    struct Focal_Layer *layers = tree->layers;
    struct Focal_Layer *layer;
    uint16_t old_parent, ancestor;

    if (index == 0 || after == index || !is_live(tree, index) ||
        !is_live(tree, parent))
        return;
    for (ancestor = parent; ancestor != FOCAL_LAYER_NONE;
         ancestor = layers[ancestor].model.parent)
        if (ancestor == index) return;
    if (after != FOCAL_LAYER_NONE &&
        (!is_live(tree, after) || layers[after].model.parent != parent))
        return;

    layer = &layers[index];
    old_parent = layer->model.parent;
    if (old_parent == parent && previous_sibling(tree, index) == after)
        return;

    unlink_child(tree, old_parent, index);
    if (after == FOCAL_LAYER_NONE) {
        layer->model.next_sibling = layers[parent].model.first_child;
        layers[parent].model.first_child = index;
    } else {
        layer->model.next_sibling = layers[after].model.next_sibling;
        layers[after].model.next_sibling = index;
    }
    layer->model.parent = parent;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
    map_changed(tree, index);
}

uint16_t Focal_Layer_find(const struct Focal_LayerTree *tree, uint32_t id)
{
    uint16_t index;
    /* Removal clears a slot's identity. Nonzero ids can be found directly
     * without following the tree's parent and sibling links. A zero id
     * additionally needs reachability, to distinguish it from freed slots. */
    for (index = 0; index < tree->count; ++index)
        if (tree->layers[index].model.id == id && (id || is_live(tree, index))) {
            if (tree->find_slots) *tree->find_slots += index + 1u;
            return index;
        }
    if (tree->find_slots) *tree->find_slots += tree->count;
    return FOCAL_LAYER_NONE;
}

void Focal_Layer_setFrame(struct Focal_LayerTree *tree, uint16_t index,
                         float x, float y, float width, float height)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || (layer->model.frame_x == x && layer->model.frame_y == y &&
                   layer->model.width == width && layer->model.height == height))
        return;
    if (layer->model.frame_x != x || layer->model.frame_y != y) map_changed(tree, index);
    layer->model.frame_x = x;
    layer->model.frame_y = y;
    layer->model.width = width;
    layer->model.height = height;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
}

void Focal_Layer_setPosition(struct Focal_LayerTree *tree, uint16_t index,
                            float x, float y)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || (layer->model.position_x == x && layer->model.position_y == y))
        return;
    layer->model.position_x = x;
    layer->model.position_y = y;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
    map_changed(tree, index);
}

void Focal_Layer_setBoundsOrigin(struct Focal_LayerTree *tree, uint16_t index,
                                 float x, float y)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || (layer->model.bounds_origin_x == x && layer->model.bounds_origin_y == y))
        return;
    layer->model.bounds_origin_x = x;
    layer->model.bounds_origin_y = y;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
    map_changed(tree, index);
}

void Focal_Layer_setScale(struct Focal_LayerTree *tree, uint16_t index,
                         float scale_x, float scale_y,
                         float anchor_x, float anchor_y)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || (layer->model.scale_x == scale_x && layer->model.scale_y == scale_y &&
                   layer->model.anchor_x == anchor_x && layer->model.anchor_y == anchor_y))
        return;
    /* An anchor contributes anchor * (1 - scale) to the transform. Store
     * an anchor on an unscaled axis without damaging an unchanged subtree. */
    int moved = layer->model.scale_x != scale_x || layer->model.scale_y != scale_y ||
        (scale_x != 1.0f && layer->model.anchor_x != anchor_x) ||
        (scale_y != 1.0f && layer->model.anchor_y != anchor_y);
    layer->model.scale_x = scale_x;
    layer->model.scale_y = scale_y;
    layer->model.anchor_x = anchor_x;
    layer->model.anchor_y = anchor_y;
    if (moved) mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
    /* frame + anchor - anchor need not round back to frame: compose again
     * even when no pixel moves. */
    map_changed(tree, index);
}

void Focal_Layer_setOpacity(struct Focal_LayerTree *tree, uint16_t index,
                           float opacity)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || layer->model.opacity == opacity) return;
    layer->model.opacity = opacity;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
}

void Focal_Layer_setDim(struct Focal_LayerTree *tree, uint16_t index, float dim)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    const uint8_t level = dim >= 1.0f ? 255u : dim > 0.0f ? (uint8_t)(dim * 255.0f + 0.5f) : 0u;
    if (!layer || layer->model.dim == level) return;
    layer->model.dim = level;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
}

int Focal_Layer_canDim(const struct Focal_LayerTree *tree, uint16_t index, uint32_t undimmed)
{
    const struct Focal_Layer *layers = tree->layers;
    uint16_t at = index;
    if (index >= tree->count || !(layers[index].model.flags & FOCAL_LAYER_OPAQUE)) return 0;
    for (;;) {
        const struct Focal_LayerModel *model = &layers[at].model;
        if (model->filter) return 0;
        for (uint32_t i = 0; undimmed && i < model->content.count; ++i) {
            const struct Focal_DLItem *item = &tree->arena->items[model->content.first + i];
            if (FOCAL_DL_OP(item) == FOCAL_DL_CUSTOM && item->arg - 1u < 32u &&
                (undimmed >> (item->arg - 1u) & 1u)) return 0;
        }
        if (model->first_child != FOCAL_LAYER_NONE) {
            at = model->first_child;
            continue;
        }
        while (at != index && layers[at].model.next_sibling == FOCAL_LAYER_NONE)
            at = layers[at].model.parent;
        if (at == index) return 1;
        at = layers[at].model.next_sibling;
    }
}

void Focal_Layer_filterChanged(struct Focal_LayerTree *tree, uint16_t index)
{
    uint16_t descendant;
    if (!is_live(tree, index)) return;
    tree->layers[index].model.content_revision++;
    /* A filter applies to the whole composite, including children of an
     * owner with no paint items of its own. Clear every partial redraw. */
    descendant = index;
    do {
        struct Focal_Layer *layer = &tree->layers[descendant];
        layer->draw.dirty_count = 0;
        mark(layer, FOCAL_LAYER_CHANGED_CONTENT);
        if (layer->model.first_child != FOCAL_LAYER_NONE) {
            descendant = layer->model.first_child;
            continue;
        }
        while (descendant != index && tree->layers[descendant].model.next_sibling == FOCAL_LAYER_NONE)
            descendant = tree->layers[descendant].model.parent;
        if (descendant == index) break;
        descendant = tree->layers[descendant].model.next_sibling;
    } while (1);
}

void Focal_Layer_setFilter(struct Focal_LayerTree *tree, uint16_t index, uint8_t filter)
{
    struct Focal_Layer *layer;
    if (!is_live(tree, index)) return;
    layer = &tree->layers[index];
    if (layer->model.filter == filter) return;
    if (layer->model.filter && tree->filter_removed)
        tree->filter_removed(tree, layer->model.id, layer->model.filter);
    layer->model.filter = filter;
    Focal_Layer_filterChanged(tree, index);
}

void Focal_Layer_setFlags(struct Focal_LayerTree *tree, uint16_t index,
                         uint16_t flags)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || layer->model.flags == flags) return;
    layer->model.flags = flags;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
}

void Focal_Layer_setHalo(struct Focal_LayerTree *tree, uint16_t index,
                        float halo)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    if (!layer || layer->model.halo == halo) return;
    layer->model.halo = halo;
    mark(layer, FOCAL_LAYER_CHANGED_PROPERTIES);
}

/* The boxes of the items that changed, or a layer's dirty rectangles: past
 * their number the nearest two join. */
struct dirty_rects {
    struct FM_Rect set[FOCAL_LAYER_DIRTY_RECTS];
    unsigned int count;
};

static void note_changed(void *context, const int16_t box[4])
{
    struct dirty_rects *dirty = context;
    dirty->count = FM_Rects_addNearest(dirty->set, dirty->count, FOCAL_LAYER_DIRTY_RECTS,
                                       FM_Rect_fromBox(box));
}

void Focal_Layer_setContent(struct Focal_LayerTree *tree, uint16_t index,
                           struct Focal_DLSpan span)
{
    struct Focal_Layer *layer = layer_at(tree, index);
    enum Focal_DLDifference difference;
    struct dirty_rects changed;
    uint32_t i;
    /* A pending change with no rectangles already repaints the whole layer.
     * A filter can move pixels away from their items, so a filtered layer or
     * subtree repaints whole too. */
    int whole;
    if (!layer) return;
    changed.count = 0;
    whole = (layer->draw.changes & FOCAL_LAYER_ADDED) ||
        ((layer->draw.changes & FOCAL_LAYER_CHANGED_CONTENT) && !layer->draw.dirty_count) ||
        filtered_in_chain(tree, index);
    /* Content that paints the same, laid out again, damages nothing; its
     * sublayers damage their own boxes. Items that changed in place damage
     * only their boxes, as a stock value's glyphs on a screen-sized layer. */
    difference = (layer->draw.changes & FOCAL_LAYER_ADDED) ? FOCAL_DL_DIFFERENT :
        Focal_DLSpan_difference(tree->arena, &layer->model.content, &span,
                                whole ? 0 : note_changed, &changed);
    /* Its texts are the same ones: they keep the glyphs already resolved. */
    if (difference != FOCAL_DL_DIFFERENT)
        Focal_DLSpan_keepRuns(tree->arena, &layer->model.content, &span);
    layer->model.content = span;
    if (difference == FOCAL_DL_SAME) return;
    layer->model.paints = 0;
    for (i = 0; i < span.count && !layer->model.paints; ++i)
        layer->model.paints = (uint16_t)Focal_DLOp_paints(FOCAL_DL_OP(&tree->arena->items[span.first + i]));
    layer->model.content_revision++;
    content_changed(tree);
    if (difference == FOCAL_DL_DIFFERENT_IN_BOXES) {
        for (i = 0; i < changed.count; ++i) {
            int16_t box[4];
            FM_Rect_toBox(box, changed.set[i]);
            Focal_Layer_needsDisplayInRect(tree, index, box);
        }
        return;
    }
    layer->draw.dirty_count = 0;
    mark(layer, FOCAL_LAYER_CHANGED_CONTENT);
}

void Focal_Layer_redraw(struct Focal_LayerTree *tree, uint16_t index)
{
    struct Focal_Layer *layer = index < tree->count ? layer_at(tree, index) : 0;
    if (!layer) return;
    layer->draw.dirty_count = 0;
    mark(layer, FOCAL_LAYER_CHANGED_CONTENT);
}

void Focal_Layer_needsDisplayInRect(struct Focal_LayerTree *tree,
                                     uint16_t index, const int16_t rect[4])
{
    struct Focal_Layer *layer = layer_at(tree, index);
    struct dirty_rects dirty = {.count = 0};
    unsigned int i;
    if (!layer) return;
    for (i = 0; i < layer->draw.dirty_count; ++i) note_changed(&dirty, layer->draw.dirty[i]);
    note_changed(&dirty, rect);
    for (i = 0; i < dirty.count; ++i) FM_Rect_toBox(layer->draw.dirty[i], dirty.set[i]);
    layer->draw.dirty_count = (uint8_t)dirty.count;
    mark(layer, FOCAL_LAYER_CHANGED_CONTENT);
}

void Focal_Layer_contentMap(const struct Focal_LayerTree *tree, uint16_t index,
                           struct Focal_LayerMap *map)
{
    read_maps(tree, index, 0, map);
}

void Focal_Layer_frameMap(const struct Focal_LayerTree *tree, uint16_t index,
                         struct Focal_LayerMap *map)
{
    read_maps(tree, index, map, 0);
}

void Focal_Layer_maps(const struct Focal_LayerTree *tree, uint16_t index,
                      struct Focal_LayerMap *frame, struct Focal_LayerMap *content)
{
    read_maps(tree, index, frame, content);
}

void Focal_Layer_mapsBelow(const struct Focal_LayerTree *tree, uint16_t index,
                           float parent_opacity, unsigned int parent_dim,
                           struct Focal_LayerMap *frame,
                           struct Focal_LayerMap *content)
{
    if (index >= tree->capacity) {
        read_maps(tree, index, frame, content);
        return;
    }
    compose_stale(tree);
    shaded_maps(tree, index, shade_step((struct shade){parent_opacity, parent_dim},
                                        &tree->layers[index]), frame, content);
}

unsigned int Focal_LayerTree_damage(const struct Focal_LayerTree *tree,
                                   int width, int height, struct FM_Rect *out,
                                   unsigned int count, unsigned int capacity)
{
    struct chain_walk walk;
    uint16_t index;

    if (!capacity) return 0;
    if (count > capacity) count = capacity;
    count = FM_Rects_addDisjoint(out, count, capacity, FM_Rect_fromBox(tree->removed_box));
    chain_begin(&walk, tree, width, height);
    for (index = 0; tree->count && index != FOCAL_LAYER_NONE;
         index = preorder_next(tree, index)) {
        const struct Focal_Layer *layer = &tree->layers[index];
        unsigned int changes = layer->draw.changes;
        struct chain_level scratch;
        const struct chain_level *chain = chain_enter(&walk, index, &scratch);
        int moved = chain->moved;
        int repainted = changes & (FOCAL_LAYER_CHANGED_CONTENT | FOCAL_LAYER_ADDED);
        struct Focal_LayerMap frame, content;
        struct FM_Rect now;
        float opacity;

        if (!moved && !repainted) continue;
        /* Damage of the whole screen cannot grow: a page being dimmed ends
         * the walk before its descendants' boxes are composed. */
        if (count == 1 && out[0].left <= 0 && out[0].top <= 0 &&
            out[0].right >= width && out[0].bottom >= height) break;
        shaded_maps(tree, index, chain->shade, &frame, &content);
        now = current_box(&walk, chain, &frame);
        opacity = frame.opacity;
        /* A frame may move a layer and put it back, as the navigation and a
         * presentation both applying their pushes to one page do; the net
         * state is what the screen shows, so only that damages. Content that
         * moved under a mask it fills keeps its clipped box, so its origin
         * is compared too. */
        if (moved && !repainted &&
            FM_Rect_equal(now, FM_Rect_fromBox(layer->draw.drawn_box)) &&
            opacity == layer->draw.drawn_opacity && frame.dim == layer->draw.drawn_dim &&
            layer->model.flags == layer->draw.drawn_flags &&
            content.x == layer->draw.drawn_x && content.y == layer->draw.drawn_y) continue;
        if (moved || (changes & FOCAL_LAYER_ADDED) || !(changes & FOCAL_LAYER_CHANGED_CONTENT) ||
            !layer->draw.dirty_count) {
            count = FM_Rects_addDisjoint(out, count, capacity, FM_Rect_fromBox(layer->draw.drawn_box));
            count = FM_Rects_addDisjoint(out, count, capacity, now);
            continue;
        }
        {
            /* A layer whose last item went away has no box now: what it drew
             * is still on screen and clears within the box it drew. */
            const struct FM_Rect within = FM_Rect_empty(now) ?
                FM_Rect_fromBox(layer->draw.drawn_box) : now;
            unsigned int r;
            for (r = 0; r < layer->draw.dirty_count; ++r) {
                const int16_t *dirty = layer->draw.dirty[r];
                if (dirty[2] <= dirty[0] || dirty[3] <= dirty[1]) continue;
                count = FM_Rects_addDisjoint(out, count, capacity, FM_Rect_intersect(
                    screen_rect(&content, dirty[0], dirty[1], dirty[2], dirty[3],
                                width, height), within));
            }
        }
    }
    return count;
}

void Focal_LayerTree_drawn(struct Focal_LayerTree *tree, int width, int height)
{
    struct chain_walk walk;
    uint16_t index;

    memset(tree->removed_box, 0, sizeof tree->removed_box);
    chain_begin(&walk, tree, width, height);
    for (index = 0; tree->count && index != FOCAL_LAYER_NONE;
         index = preorder_next(tree, index)) {
        struct Focal_Layer *layer = &tree->layers[index];
        struct Focal_LayerMap frame, content;
        struct chain_level scratch;
        const struct chain_level *chain = chain_enter(&walk, index, &scratch);
        shaded_maps(tree, index, chain->shade, &frame, &content);
        FM_Rect_toBox(layer->draw.drawn_box, current_box(&walk, chain, &frame));
        layer->draw.drawn_opacity = frame.opacity;
        layer->draw.drawn_dim = (uint8_t)frame.dim;
        layer->draw.drawn_flags = layer->model.flags;
        layer->draw.drawn_x = content.x;
        layer->draw.drawn_y = content.y;
        layer->draw.changes = 0;
        layer->draw.dirty_count = 0;
    }
}

void Focal_LayerTree_drawnUnchanged(struct Focal_LayerTree *tree)
{
    memset(tree->removed_box, 0, sizeof tree->removed_box);
    for (uint16_t index = 0; index < tree->count; ++index) {
        tree->layers[index].draw.changes = 0;
        tree->layers[index].draw.dirty_count = 0;
    }
}

/* Whether the point lies in the layer's frame under `frame`. */
static int in_frame(const struct Focal_LayerMap *frame,
                    const struct Focal_Layer *layer, float x, float y)
{
    float local_x, local_y;
    if (!(frame->scale_x != 0.0f && frame->scale_y != 0.0f)) return 0;
    local_x = (x - frame->x) / frame->scale_x;
    local_y = (y - frame->y) / frame->scale_y;
    return local_x >= 0.0f && local_x < layer->model.width &&
        local_y >= 0.0f && local_y < layer->model.height;
}

static uint16_t hit_node(const struct Focal_LayerTree *tree, uint16_t index,
                         float x, float y);

/* The deepest hit among a layer's sublayers, in reverse paint order: hosted
 * children last, in child order; inline children before them, in the order of
 * the sublayer items in the parent's list. */
static uint16_t hit_sublayers(const struct Focal_LayerTree *tree, uint16_t parent,
                              float x, float y)
{
    const struct Focal_Layer *layers = tree->layers;
    const struct Focal_DLArena *arena = tree->arena;
    const struct Focal_DLSpan *span = &layers[parent].model.content;
    uint16_t hit = FOCAL_LAYER_NONE, child;
    uint32_t i;

    if (arena && span->count && span->first <= arena->items_used &&
        span->count <= arena->items_used - span->first) {
        for (i = 0; i < span->count; ++i) {
            const struct Focal_DLItem *item = &arena->items[span->first + i];
            uint16_t sublayer;
            uint16_t result;
            if (FOCAL_DL_OP(item) != FOCAL_DL_SUBLAYER || item->arg >= tree->capacity)
                continue;
            sublayer = (uint16_t)item->arg;
            if (layers[sublayer].model.parent != parent ||
                !(layers[sublayer].model.flags & FOCAL_LAYER_INLINE) ||
                !is_live(tree, sublayer))
                continue;
            result = hit_node(tree, sublayer, x, y);
            if (result != FOCAL_LAYER_NONE) hit = result;
        }
    }
    for (child = layers[parent].model.first_child; child != FOCAL_LAYER_NONE;
         child = layers[child].model.next_sibling) {
        uint16_t result;
        if (layers[child].model.flags & FOCAL_LAYER_INLINE) continue;
        result = hit_node(tree, child, x, y);
        if (result != FOCAL_LAYER_NONE) hit = result;
    }
    return hit;
}

/* The deepest layer under the point at or below `index`, which the caller
 * has already found inside its ancestors' masks. */
static uint16_t hit_node(const struct Focal_LayerTree *tree, uint16_t index,
                         float x, float y)
{
    const struct Focal_Layer *layer = &tree->layers[index];
    struct Focal_LayerMap frame;
    uint16_t hit;
    int inside;

    if (layer->model.flags & FOCAL_LAYER_HIDDEN) return FOCAL_LAYER_NONE;
    read_maps(tree, index, &frame, 0);
    if (!(frame.opacity > 0.0f)) return FOCAL_LAYER_NONE;
    inside = in_frame(&frame, layer, x, y);
    if (!(layer->model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS) || inside) {
        hit = hit_sublayers(tree, index, x, y);
        if (hit != FOCAL_LAYER_NONE) return hit;
    }
    return inside && (layer->model.flags & FOCAL_LAYER_INTERACTIVE) ? index : FOCAL_LAYER_NONE;
}

uint16_t Focal_Layer_hitTest(const struct Focal_LayerTree *tree, float x,
                            float y, float *local_x, float *local_y)
{
    uint16_t index;
    struct Focal_LayerMap content;

    if (!tree->count) return FOCAL_LAYER_NONE;
    index = hit_node(tree, 0, x, y);
    if (index == FOCAL_LAYER_NONE) return FOCAL_LAYER_NONE;
    read_maps(tree, index, 0, &content);
    *local_x = (x - content.x) / content.scale_x;
    *local_y = (y - content.y) / content.scale_y;
    return index;
}

uint32_t Focal_Layer_hitRegion(const struct Focal_LayerTree *tree,
                              uint16_t index, float x, float y)
{
    const struct Focal_DLArena *arena = tree->arena;
    const struct Focal_DLSpan *span;
    uint32_t hit = 0, i;

    if (!arena || index >= tree->capacity) return 0;
    span = &tree->layers[index].model.content;
    if (span->first > arena->items_used ||
        span->count > arena->items_used - span->first)
        return 0;
    for (i = 0; i < span->count; ++i) {
        const struct Focal_DLItem *item = &arena->items[span->first + i];
        float x0, y0, x1, y1;
        if (FOCAL_DL_OP(item) != FOCAL_DL_HIT) continue;
        x0 = (float)item->x / FOCAL_DL_SUBPIXEL;
        y0 = (float)item->y / FOCAL_DL_SUBPIXEL;
        x1 = (float)(item->x + item->w) / FOCAL_DL_SUBPIXEL;
        y1 = (float)(item->y + item->h) / FOCAL_DL_SUBPIXEL;
        if (x >= x0 && x < x1 && y >= y0 && y < y1) hit = item->arg;
    }
    return hit;
}

void Focal_LayerTree_compact(struct Focal_LayerTree *tree)
{
    uint32_t live = 0;
    uint16_t index;

    for (index = 0; tree->count && index != FOCAL_LAYER_NONE;
         index = preorder_next(tree, index))
        tree->compact_spans[live++] = &tree->layers[index].model.content;
    Focal_DLArena_compact(tree->arena, tree->compact_spans, live);
}
