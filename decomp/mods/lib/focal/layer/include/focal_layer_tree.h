#ifndef FOCAL_LAYER_TREE_H
#define FOCAL_LAYER_TREE_H

/* The compositor's layer tree:
 * Core Animation's layer properties, each layer's display list, change marks,
 * damage and hit testing. Layout and components change it on the UI task; the
 * GL composer reads it and steps its flights on VGLIB, never at the same time.
 * Freestanding: no Clay, GL or allocator. It knows nothing of menus, lists or
 * input. */

#include <stdint.h>
#include "../../display-list/include/focal_display_list.h"
#include "fm_rect.h"

#define FOCAL_LAYER_NONE 0xffffu
#define FOCAL_LAYER_DIRTY_RECTS 2u

enum Focal_LayerFlags {
    /* Drawn at the FOCAL_DL_SUBLAYER item that names it in its parent's list.
     * Without it the layer is hosted: drawn after its parent's own items, in
     * child order. */
    FOCAL_LAYER_INLINE = 1u << 0,
    /* Core Animation's opaque: its content paints every pixel of its frame. */
    FOCAL_LAYER_OPAQUE = 1u << 1,
    /* Hides the layer and its descendants. */
    FOCAL_LAYER_HIDDEN = 1u << 2,
    /* Hit testing may return it. */
    FOCAL_LAYER_INTERACTIVE = 1u << 3,
    /* Its frame clips its content and sublayers (CA's masksToBounds). */
    FOCAL_LAYER_MASKS_TO_BOUNDS = 1u << 4,
};

/* A layer's stored map: whether it must be composed again before it is read.
 * Composing visits only layers marked here, top down. */
enum Focal_LayerMapState {
    /* Its own transform, position, bounds origin, opacity or parent changed
     * since its map was composed; composing it marks its children. */
    FOCAL_LAYER_MAP_STALE = 1u << 0,
    /* A descendant's map is stale. Set on every ancestor of a stale layer. */
    FOCAL_LAYER_MAP_STALE_BELOW = 1u << 1,
};

/* A composed map from a layer's coordinates to the screen. */
struct Focal_LayerMap {
    float scale_x, scale_y, x, y, opacity;
    unsigned int dim; /* 0 to 255, composed like the opacity */
};

/* A content map's placement as stored per layer: its opacity is composed
 * from the ancestors when the map is read. */
struct Focal_LayerPlacement {
    float scale_x, scale_y, x, y;
};

/* What changed since the layer was last drawn (Focal_LayerTree_drawn). */
enum Focal_LayerChanges {
    FOCAL_LAYER_CHANGED_PROPERTIES = 1u << 0,
    FOCAL_LAYER_CHANGED_CONTENT = 1u << 1,
    FOCAL_LAYER_ADDED = 1u << 2,
};

/* Floats are pixels. Coordinates follow the plan's departures from Core
 * Animation: `frame` places the layer in its parent's content coordinates,
 * `position` offsets it from there, and `anchor` is relative to the frame's
 * top-left corner. A point p of the layer's content maps into its parent's
 * content as frame + anchor * (1 - scale) + position + scale * (p -
 * bounds_origin). Boxes are half-open.
 *
 * A layer is its model part, which layout and motion write, and its draw
 * part, which records what changed since the last draw and what that draw
 * composed. */
struct Focal_LayerModel {
    uint32_t id;      /* the element id of the component that declared it */
    uint16_t parent, first_child, next_sibling;
    uint16_t flags;   /* enum Focal_LayerFlags */
    uint16_t paints;  /* its content has items that put pixels on screen */
    uint8_t filter;   /* opaque filter handle; zero means none */
    /* How much the red, green and blue of everything the layer and its
     * descendants paint are darkened: 0 not at all, 255 to black. */
    uint8_t dim;
    float frame_x, frame_y, width, height;
    float bounds_origin_x, bounds_origin_y;
    float position_x, position_y;
    float scale_x, scale_y, anchor_x, anchor_y;
    float opacity;
    float halo; /* how far its content paints outside its frame */
    struct Focal_DLSpan content;
    uint32_t content_revision;
};

struct Focal_LayerDraw {
    uint16_t changes; /* enum Focal_LayerChanges */
    uint8_t dirty_count;
    uint8_t drawn_dim; /* the composed dim as last drawn */
    uint16_t drawn_flags; /* the model's `flags` as last drawn */
    /* setNeedsDisplayInRect since the last draw, in content coordinates; past
     * FOCAL_LAYER_DIRTY_RECTS the nearest two merge. */
    int16_t dirty[FOCAL_LAYER_DIRTY_RECTS][4]; /* x0, y0, x1, y1 */
    /* As last drawn: the composed screen box including the halo, clipped to
     * the screen (x0, y0, x1, y1; empty when x1 <= x0), the composed
     * opacity, and where its content's origin was on screen. The clipped box
     * alone cannot show content moving under a mask it fills, as a scroll
     * view's content does. */
    int16_t drawn_box[4];
    uint16_t map_state; /* enum Focal_LayerMapState */
    float drawn_opacity;
    float drawn_x, drawn_y;
    /* Its content map's placement, composed once from its parent's and its
     * own model; current unless map_state says otherwise. Its frame map is
     * one step from its parent's, so it is not stored. */
    struct Focal_LayerPlacement map;
};

struct Focal_Layer {
    struct Focal_LayerModel model;
    struct Focal_LayerDraw draw;
};

struct Focal_LayerTree {
    struct Focal_Layer *layers;
    uint16_t capacity, count; /* index 0 is the root once added */
    uint16_t free_list;       /* removed slots, linked through next_sibling */
    struct Focal_DLArena *arena;
    /* capacity entries, for Focal_LayerTree_compact */
    struct Focal_DLSpan **compact_spans;
    /* Set when a layer was removed since the last draw: its drawn box is
     * damage the next frame must repaint. */
    int16_t removed_box[4];
    /* When set, Focal_Layer_find adds the slots it visits here. */
    unsigned int *find_slots;
    /* When set, each layer step composed into a map is added here: one per
     * stale layer composed, and one per frame map read. */
    unsigned int *map_steps;
    /* Notify the filter owner before a live filter is replaced or removed. */
    void (*filter_removed)(struct Focal_LayerTree *, uint32_t layer_id, uint8_t filter);
    /* Changes whenever a layer's content draws differently or a layer is
     * removed: what was derived from this tree's content is current while it
     * is unchanged. Init sets 1, so a holder forgets what it derived from a
     * tree before that tree was set up again. Never 0. */
    uint32_t content_generation;
};

void Focal_LayerTree_init(struct Focal_LayerTree *tree, struct Focal_Layer *layers,
                         uint16_t capacity, struct Focal_DLArena *arena,
                         struct Focal_DLSpan **compact_spans);

/* Add a layer as the last child of `parent` (FOCAL_LAYER_NONE for the root,
 * which must be the first layer added). Properties start as Core Animation's
 * defaults: no offset or scroll, scale 1, opacity 1, empty frame and content.
 * Return its index, or FOCAL_LAYER_NONE when the table is full or a second
 * root is added. Ids are unique among live layers. */
uint16_t Focal_Layer_add(struct Focal_LayerTree *tree, uint16_t parent,
                       uint32_t id, uint16_t flags);
/* Remove a layer and its subtree; their content spans become arena holes and
 * their drawn boxes join removed_box. Removing the root empties the tree. */
void Focal_Layer_remove(struct Focal_LayerTree *tree, uint16_t index);
/* Move a layer to be the child of `parent` after `after` (FOCAL_LAYER_NONE: the
 * first child). Hosted children draw in this order. */
void Focal_Layer_move(struct Focal_LayerTree *tree, uint16_t index,
                    uint16_t parent, uint16_t after);
/* The index of the layer with element id `id`, or FOCAL_LAYER_NONE. */
uint16_t Focal_Layer_find(const struct Focal_LayerTree *tree, uint32_t id);
/* Whether slot `index` holds the live layer with nonzero id `id`: what
 * Focal_Layer_find(tree, id) == index answers, without the search. Removal
 * clears a slot's id, and no two live layers share one. */
static inline int Focal_Layer_holds(const struct Focal_LayerTree *tree, uint16_t index,
                                    uint32_t id)
{
    return id && index < tree->count && tree->layers[index].model.id == id;
}

/* Property setters mark FOCAL_LAYER_CHANGED_PROPERTIES only when a value
 * changes. */
void Focal_Layer_setFrame(struct Focal_LayerTree *tree, uint16_t index,
                         float x, float y, float width, float height);
void Focal_Layer_setPosition(struct Focal_LayerTree *tree, uint16_t index,
                            float x, float y);
void Focal_Layer_setBoundsOrigin(struct Focal_LayerTree *tree, uint16_t index,
                                 float x, float y);
void Focal_Layer_setScale(struct Focal_LayerTree *tree, uint16_t index,
                         float scale_x, float scale_y,
                         float anchor_x, float anchor_y);
void Focal_Layer_setOpacity(struct Focal_LayerTree *tree, uint16_t index,
                           float opacity);
/* Darken everything the layer and its descendants paint: `dim` is clamped to
 * 0 (unchanged) .. 1 (black) and kept in 255ths. Over an opaque bottom this
 * is the picture a black layer at opacity `dim` above them gives, with no
 * pixel blended, if everything in the layer can dim (Focal_Layer_canDim). */
void Focal_Layer_setDim(struct Focal_LayerTree *tree, uint16_t index, float dim);
/* Whether setDim gives that picture: the layer is opaque, and nothing it or a
 * descendant paints comes from a filter, which may read pixels that are
 * already dimmed, or from a custom drawer in `undimmed`, a bit per drawer (its
 * id less one) that leaves the dim to others. */
int Focal_Layer_canDim(const struct Focal_LayerTree *tree, uint16_t index, uint32_t undimmed);
/* Replace the opaque filter handle, releasing the old active filter through
 * filter_removed before changing it. A changed filter redraws the subtree. */
void Focal_Layer_setFilter(struct Focal_LayerTree *tree, uint16_t index, uint8_t filter);
/* A filter's parameters changed: advance the owner's content revision and
 * redraw its entire subtree, clearing partial damage. */
void Focal_Layer_filterChanged(struct Focal_LayerTree *tree, uint16_t index);
void Focal_Layer_setFlags(struct Focal_LayerTree *tree, uint16_t index,
                         uint16_t flags);
void Focal_Layer_setHalo(struct Focal_LayerTree *tree, uint16_t index,
                        float halo);

/* Replace a layer's display list with `span` (already written to the arena);
 * the old span becomes a hole. When the new list draws differently, advances
 * content_revision and marks FOCAL_LAYER_CHANGED_CONTENT, which repaints the
 * whole frame box, or only the changed items' boxes when the lists differ in
 * place (Focal_DLSpan_difference) and no filter applies to the layer; a list
 * that paints the same changes nothing. */
void Focal_Layer_setContent(struct Focal_LayerTree *tree, uint16_t index,
                           struct Focal_DLSpan span);
/* Draw the layer again with its content unchanged (assets it drew blank
 * have arrived): damages its whole frame box. */
void Focal_Layer_redraw(struct Focal_LayerTree *tree, uint16_t index);
/* Core Animation's setNeedsDisplayInRect, after Focal_Layer_setContent: the
 * new content differs from the drawn content only inside `rect` (content
 * coordinates, x0, y0, x1, y1), which covers everything the change paints,
 * shadows included. The content change then damages only these rectangles. */
void Focal_Layer_needsDisplayInRect(struct Focal_LayerTree *tree,
                                     uint16_t index, const int16_t rect[4]);

/* The map of a layer's content (including its own bounds origin) and of its
 * frame (without it). Maps are stored per layer and composed again, top down,
 * only where a setter changed a layer or an ancestor since they were last
 * read; these calls compose what is stale first. The tree is const to its
 * readers, and the stored maps are the draw part's. */
void Focal_Layer_contentMap(const struct Focal_LayerTree *tree, uint16_t index,
                           struct Focal_LayerMap *map);
void Focal_Layer_frameMap(const struct Focal_LayerTree *tree, uint16_t index,
                         struct Focal_LayerMap *map);
/* Both maps, equal to the two calls above. */
void Focal_Layer_maps(const struct Focal_LayerTree *tree, uint16_t index,
                      struct Focal_LayerMap *frame, struct Focal_LayerMap *content);
/* Both maps, for a walk that holds the composed opacity of the layer's
 * parent (1 for the root): equal to Focal_Layer_maps without walking the
 * layer's ancestors. Opacity is composed top down, root first. */
void Focal_Layer_mapsBelow(const struct Focal_LayerTree *tree, uint16_t index,
                           float parent_opacity, unsigned int parent_dim,
                           struct Focal_LayerMap *frame,
                           struct Focal_LayerMap *content);

/* Rectangles of the width x height screen to repaint for the changes since
 * the last Focal_LayerTree_drawn: per changed layer its drawn and current
 * boxes (or its dirty rectangles mapped to the screen when only its content
 * changed and they are set), changes inherited by descendants, and
 * removed_box, added to the `count` disjoint rectangles already in `out`
 * (damage a frame that was not drawn left). Rectangles are disjoint and
 * merge into their bounding rectangle past `capacity`, which is at least 1.
 * Return the count; 0 means nothing changed. */
unsigned int Focal_LayerTree_damage(const struct Focal_LayerTree *tree,
                                   int width, int height, struct FM_Rect *out,
                                   unsigned int count, unsigned int capacity);
/* Record every layer's current box and opacity as drawn and clear the change
 * marks, dirty rectangles and removed_box. Call after a frame is drawn. */
void Focal_LayerTree_drawn(struct Focal_LayerTree *tree, int width, int height);
/* Clear the change marks and dirty rectangles after a frame whose damage was
 * empty: every changed layer already shows as drawn, so nothing is recomposed. */
void Focal_LayerTree_drawnUnchanged(struct Focal_LayerTree *tree);

/* The deepest visible, interactive layer containing the screen point, in
 * reverse paint order, honoring masks and hidden or transparent ancestors;
 * the point in its content coordinates goes to *local_x, *local_y, ready for
 * Focal_Layer_hitRegion. Hosted children are above inline ones; inline ones
 * are above each other in the order of their sublayer items, and an inline
 * layer no item names is neither drawn nor hit. FOCAL_LAYER_NONE, with the
 * outputs untouched, when none does. */
uint16_t Focal_Layer_hitTest(const struct Focal_LayerTree *tree, float x,
                            float y, float *local_x, float *local_y);
/* The element id of the last FOCAL_DL_HIT item in the layer's own list that
 * contains the point in content coordinates, or 0. */
uint32_t Focal_Layer_hitRegion(const struct Focal_LayerTree *tree,
                              uint16_t index, float x, float y);

/* Compact the arena around every live layer's content. Call only while no
 * frame built from the tree is in flight. */
void Focal_LayerTree_compact(struct Focal_LayerTree *tree);

#endif
