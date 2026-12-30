#ifndef FOCAL_LAYER_LAYOUT_H
#define FOCAL_LAYER_LAYOUT_H

/* Layout: Clay components into layer display lists.
 *
 * One Clay context serves every layout, one after another. A layout runs a
 * component function as the root of a Clay pass at a layer's size, converts
 * Clay's render commands straight into display-list items, and drops Clay's
 * output. Inside a pass, components declare two kinds of sublayer:
 *
 *   FOCAL_LAYER(id, ...)            an inline sublayer: its content comes from
 *                                  this same pass, drawn where it appears.
 *   FOCAL_LAYER_MEMO(id, Component, &props, ...)
 *                                  a sublayer laid out alone, in its own pass,
 *                                  by `Component`, which takes its props by
 *                                  value and has FOCAL_MEMOIZABLE beside its
 *                                  definition. This pass only
 *                                  reserves its box (the declaration's sizing
 *                                  must not depend on its content, and its
 *                                  other fields draw nothing: the component
 *                                  draws its own background). Its props are
 *                                  copied when declared. After this pass the
 *                                  sublayer is laid out again only if its
 *                                  props bytes, its component, the
 *                                  environment or its size changed, or on
 *                                  each pass while it is declared with
 *                                  FOCAL_LAYER_MEMO_EVERY_PASS.
 *
 * Both kinds are drawn where they are declared, in the order of their
 * parent's items. A sublayer's parent is the layer that draws the element
 * enclosing it: the innermost enclosing sublayer, or the pass's own layer
 * inside an element floating at Clay's root, whose items that layer draws.
 * A layer's element id is its identity across passes: a sublayer this pass
 * declares again keeps its tree slot and its properties; one it no longer
 * declares is removed. Hosted layers (list cells) are added by components
 * with Focal_LayerLayout_host, laid out alone, and positioned by their owner.
 * Elements declared `.interactive = true` or `.focusable = true` (our Clay
 * fork's flags, as `.layer` is) become FOCAL_DL_HIT or FOCAL_DL_FOCUS items with
 * their element id, in their layer's list; a layer whose list has a HIT item
 * is FOCAL_LAYER_INTERACTIVE. A layer element declared with `.clip` clips its
 * content and is FOCAL_LAYER_MASKS_TO_BOUNDS, so hit testing honors it too.
 * A layer whose element's own background is opaque with square corners is
 * FOCAL_LAYER_OPAQUE. A soft shadow is a Clay CUSTOM
 * element whose customData is a struct Focal_LayerShadow; it becomes an
 * FOCAL_DL_SHADOW item. A CUSTOM element whose customData is
 * Focal_LayerLayout_gradient's becomes a FOCAL_DL_GRADIENT item. Item boxes are in their layer's content coordinates:
 * the layer element's own box has its top-left at 0,0.
 * Nothing here knows about lists or menus. */

#include <stdint.h>
#include "clay.h"
#include "../../display-list/include/focal_display_list.h"
#include "../../layer/include/focal_layer_tree.h"

struct Focal_LayerShadow {
    Clay_Color color;
    unsigned int radius;
    int offset_y;
    float spread; /* Expand the silhouette before the blur. */
};

/* Build customData for a Clay custom element during a layout pass. The
 * returned data and a copy of the payload live through conversion of that
 * pass. Returns 0 and fails the pass if its props arena is full. */
void *Focal_LayerLayout_custom(uint32_t drawer, const void *payload, uint32_t size);
/* Meshes can exceed the props arena and the layout task's stack. Reserve
 * writable payload for one pass and return its customData, or fail the pass. */
void *Focal_LayerLayout_customAllocate(uint32_t drawer, uint32_t size, void **payload);
/* Full-quality GlassGroup emits more contour runs than fit in Clay's element
 * budget. One custom element writes the runs directly during conversion. */
struct Focal_LayerPainter;
typedef void (*Focal_LayerPaint)(struct Focal_LayerPainter *, const void *);
/* Copy the painter context into the pass props arena. References within it
 * must remain valid until conversion. A full arena fails the pass. */
void *Focal_LayerLayout_paint(Focal_LayerPaint paint, const void *context, uint32_t size);
/* Fill in custom-element-local pixels. Equal packed colors emit RECT;
 * otherwise emit GRADIENT, vertically or horizontally when across is nonzero.
 * Coordinate or arena overflow fails the pass, preserving previous content. */
void Focal_LayerPainter_fill(struct Focal_LayerPainter *, Clay_BoundingBox local_box,
                             Clay_Color from, Clay_Color to, int across);
/* A backdrop and its rounded tint share the exact Clay box. Emit the capture
 * before the tint so the backdrop samples the content behind that element. */
void Focal_LayerPainter_custom(struct Focal_LayerPainter *, uint32_t drawer,
                               const void *payload, uint32_t size);
void Focal_LayerPainter_roundedFill(struct Focal_LayerPainter *, Clay_Color fill,
                                    Clay_CornerRadius corners);
/* customData for a shadow element: a copy of `shadow` that lives through
 * conversion of this pass. 0, failing the pass, when the arena is full. */
/* Use its address as Clay element userData for a one-display-pixel border. */
extern char Focal_LayerLayout_pixelBorder;
void *Focal_LayerLayout_shadow(const struct Focal_LayerShadow *shadow);

/* A square-cornered fill shaded from `from` along its top edge to `to` along
 * its bottom edge, or with `across` from its left edge to its right edge. */
struct Focal_LayerGradient {
    Clay_Color from, to;
    unsigned char across;
};
/* customData for an element filled with `gradient`, which must outlive the
 * pass's conversion (a static); 0 for no gradient. */
void *Focal_LayerLayout_gradient(const struct Focal_LayerGradient *gradient);
/* customData for an element filled with a copy of `gradient` that lives
 * through conversion of this pass. 0, failing the pass, when the arena is
 * full. */
void *Focal_LayerLayout_gradientCopy(const struct Focal_LayerGradient *gradient);

/* A component: emits Clay elements for `props` into the current pass. Props
 * need only stay valid while the run that lays it out lasts. */
typedef void (*Focal_LayerComponent)(const void *props);

struct Focal_LayerLayout;

/* What a component renders and how its asset set is reported. The glyph and
 * vector sets a pass draws are added to `assets` by `collect`, which the
 * caller supplies (the toolkit prepares missing glyphs and vectors before a
 * frame publishes). */
/* Fitting text (X70_FONT_FIT) condenses in steps of this many 32nds of its
 * size, shared by labels so a screen stays inside the glyph atlas (and, with
 * glyphs a source draws on request, so that a fit asks for a level or two
 * instead of every level up to the one that fits); 0, the default, measures
 * every condense level. Read at each layout. */
extern unsigned int Focal_LayerLayout_fitStep;

/* Nonzero: fitting text that fits at no measured condense level, because its
 * glyphs' widths do not follow their cell's (stock's font draws its
 * pictures, a film's logo, by their height alone), is drawn at a smaller
 * size instead: the largest its width fits at, its font uncondensed, in the
 * middle of its line, and no smaller than this many 32nds of its own size
 * (below that it stays at the most condensed level, as with 0, the
 * default). Read at each layout. */
extern unsigned int Focal_LayerLayout_fitShrink;

/* Counted at each fit since the start, for a check: fitting texts drawn
 * smaller, and those that fit neither way (cut by their clip). */
struct Focal_LayerLayoutFits {
    unsigned int shrunk, unfitted;
};
extern struct Focal_LayerLayoutFits Focal_LayerLayout_fits;

struct Focal_LayerLayoutHooks {
    /* Clay text measurement for the pass. */
    Clay_Dimensions (*measure)(Clay_StringSlice text,
                               Clay_TextElementConfig *config, void *context);
    void *measure_context;
    /* Called once per converted text or image item. */
    void (*collect)(const struct Focal_DLItem *item, const char *text,
                    void *context);
    void *collect_context;
    /* Called before each pass runs its component for layer `index`: text the
     * previous pass's components built may be reused from here on. */
    void (*pass_begin)(struct Focal_LayerLayout *layout, uint16_t index,
                       void *context);
    void *pass_begin_context;
    /* Called after each pass publishes the lists of its layer `index`, before
     * its root sublayers lay out; layout->passes still names that pass. */
    void (*pass_end)(struct Focal_LayerLayout *layout, uint16_t index,
                     void *context);
    void *pass_context;
    /* Text a component expects to show soon (Focal_prefetchText); nonzero
     * when it was queued. */
    int (*prefetch)(Clay_StringSlice text, const Clay_TextElementConfig *config,
                    void *context);
    void *prefetch_context;
    /* Optional: count of missing-glyph estimates since collection began.
     * Advances for each missing glyph, including repeated measurements, so
     * independent passes can identify their own estimated measurements. */
    int (*estimated)(void *measure_context);
    /* The renderer's custom drawers that do not dim what they draw, a bit
     * each (Focal_Layer_canDim); without it, none is taken to. */
    const volatile uint32_t *undimmed_drawers;
};

/* Clay text measurement over a struct x70_glyphs cache, as the `glyphs`
 * context of Focal_LayerLayoutHooks.measure. */
Clay_Dimensions Focal_LayerLayout_measureGlyphs(Clay_StringSlice text,
                                                Clay_TextElementConfig *config,
                                                void *glyphs);

/* A layer laid out alone (FOCAL_LAYER_MEMO or hosted), as last laid out, kept
 * by its tree slot. `revision` is the one a hosted layer was laid out at;
 * a root's props bytes are kept in the layout's memo store, `props_size`
 * bytes at word `props_at` (none when `props_size` is 0). `environment` is
 * the one current where it was declared or hosted, and is part of its key. */
struct Focal_LayerMemo {
    uint32_t id;
    uint32_t revision;
    Focal_LayerComponent component;
    const void *environment;
    unsigned int flags : 8, props_at : 12, props_size : 12;
};

#define FOCAL_LAYER_MEMO_HOSTED 1u
#define FOCAL_LAYER_MEMO_ESTIMATED 2u

/* FNV-1a over `size` bytes, for a caller that keys a hosted layer by the
 * bytes of a props struct it keeps. */
uint32_t Focal_LayerLayout_propsHash(const void *bytes, uint32_t size);

struct Focal_LayerLayout {
    Clay_Context *clay;
    void *clay_memory;
    void *(*allocate)(unsigned int size);
    void (*release)(void *allocation);
    struct Focal_LayerTree *tree;
    struct Focal_LayerLayoutHooks hooks;
    /* Root sublayers by tree slot, as last laid out. */
    struct Focal_LayerMemo *roots;
    /* Layers laid out since Focal_LayerLayout_beginFrame, for telemetry and
     * tests. */
    unsigned int laid_out;
    /* The layer whose pass is running its component, or FOCAL_LAYER_NONE; and
     * a serial number advanced by every pass. */
    uint16_t running;
    uint32_t passes;
    /* What components read from their surroundings (FocalUI's theme): set by
     * the caller, recorded by each memo or hosted layer and current again
     * while that layer lays out alone. */
    const void *environment;
    /* Memo props copied by the passes running now, after Clay's memory, and
     * the most ever in use. */
    unsigned char *props_arena;
    uint32_t props_used, props_peak;
    /* The props bytes root sublayers were last laid out with, after the
     * props arena, and the words in use. */
    unsigned char *memo_store;
    uint32_t store_used;
    int error;
};

/* Bytes of memo props the passes running at once may hold. */
#ifndef FOCAL_LAYER_PROPS_BYTES
#define FOCAL_LAYER_PROPS_BYTES 1024u
#endif

/* Bytes of props the root sublayers in the tree keep at once. */
#ifndef FOCAL_LAYER_MEMO_STORE_BYTES
#define FOCAL_LAYER_MEMO_STORE_BYTES 1024u
#endif

/* Create the shared Clay context for at most `max_elements` elements per
 * pass, the memo props arena and the memo store, in `clay_memory` (8-byte aligned) of
 * Focal_LayerLayout_memorySize(max_elements) bytes. `roots` has one entry per tree slot. Return 0 on success. */
uint32_t Focal_LayerLayout_memorySize(uint32_t max_elements);
int Focal_LayerLayout_init(struct Focal_LayerLayout *layout,
                          struct Focal_LayerTree *tree, void *clay_memory,
                          uint32_t max_elements, struct Focal_LayerMemo *roots,
                          const struct Focal_LayerLayoutHooks *hooks);

/* The mesh writer uses this allocator for its packed payload, which can
 * exceed the props arena. Set between passes; conversion releases its blocks. */
void Focal_LayerLayout_setAllocator(struct Focal_LayerLayout *layout,
                                   void *(*allocate)(unsigned int), void (*release)(void *));

void Focal_LayerLayout_beginFrame(struct Focal_LayerLayout *layout);

/* Lay out `component` with `props` into layer `index` at its frame size, as
 * the root of one pass: replace its display list and those of the inline
 * sublayers it declares, reconcile its declared sublayers (add, keep, remove;
 * hosted ones are kept), set their frames, then lay out each FOCAL_LAYER_MEMO
 * sublayer whose props bytes, component, environment or size changed, and
 * each declared with FOCAL_LAYER_MEMO_EVERY_PASS.
 * FOCAL_LAYER_MEMO copies its props when declared, so a component builds them
 * on its stack; a props struct that points elsewhere keeps that memory valid
 * until this call returns. Return 0, or -1 with layout->error set (Clay,
 * arena, memo store or table capacity): when the pass itself fails the layer and its
 * sublayers keep their previous content; when a root sublayer's pass fails
 * that sublayer keeps its previous content. */
int Focal_LayerLayout_run(struct Focal_LayerLayout *layout, uint16_t index,
                         Focal_LayerComponent component, const void *props);

/* A hosted layer for a component that positions its own sublayers (a list's
 * cells): add or find child `id` of `host`, size it, and lay it out alone
 * with `component` when it is new or its revision, component or size
 * changed. Not during a pass. Hosted layers draw after their host's items, in
 * child order. The caller sets its position and removes it when it leaves.
 * Return its index, or FOCAL_LAYER_NONE with layout->error set. */
uint16_t Focal_LayerLayout_host(struct Focal_LayerLayout *layout, uint16_t host,
                               uint32_t id, uint32_t revision, float width,
                               float height, Focal_LayerComponent component,
                               const void *props);

/* Declarations, used inside a component like CLAY(...). The element's Clay
 * declaration fields follow the id, as in CLAY(). */
void Focal_LayerLayout_openInline(Clay_ElementId id);
/* Configure the Clay element and attach a root float to the pass root in the layer tree. */
void Focal_LayerLayout_configureInline(Clay_ElementDeclaration config);
void Focal_LayerLayout_closeInline(void);
void Focal_LayerLayout_openMemo(Clay_ElementId id, Focal_LayerComponent component,
                                const void *props, uint32_t props_bytes,
                                int every_pass);
void Focal_LayerLayout_closeMemo(void);
/* Declare an existing sublayer without laying out or replacing its content.
 * Its subtree stays intact; a missing layer is a layout error. */
void Focal_LayerLayout_openRetained(Clay_ElementId id);

#define FOCAL_LAYER(elementId, ...) \
    for (CLAY__ELEMENT_DEFINITION_LATCH = ( \
             Focal_LayerLayout_openInline(elementId), \
             Focal_LayerLayout_configureInline(CLAY__CONFIG_WRAPPER( \
                 Clay_ElementDeclaration, {.layer = true, __VA_ARGS__})), \
             0); \
         CLAY__ELEMENT_DEFINITION_LATCH < 1; \
         CLAY__ELEMENT_DEFINITION_LATCH = 1, Clay__CloseElement(), \
             Focal_LayerLayout_closeInline())

/* The entry point FOCAL_LAYER_MEMO lays `Name` out through: one line beside
 * the definition of a component that takes `Props` by value. */
#define FOCAL_MEMOIZABLE(Name, Props) \
    void Name##__memo(const void *props) { Name(*(const Props *)props); }

/* A root sublayer has no children in this pass: `Name` runs alone, with a
 * copy of `*props`. It is laid out again when the bytes of `*props` or the
 * environment change. */
#define FOCAL_LAYER_MEMO(elementId, Name, props, ...) \
    FOCAL_LAYER_MEMO_EVERY_PASS(elementId, Name, props, 0, __VA_ARGS__)

/* FOCAL_LAYER_MEMO that is also laid out on each pass declaring it while
 * `every_pass` is nonzero: a component that reads outside state as it lays
 * out. */
#define FOCAL_LAYER_MEMO_EVERY_PASS(elementId, Name, props, every_pass, ...) \
    do { \
        void Name##__memo(const void *); \
        (void)sizeof((Name(*(props)), 0)); \
        Focal_LayerLayout_openMemo(elementId, Name##__memo, props, \
                                   (uint32_t)sizeof *(props), (every_pass) != 0); \
        Clay__ConfigureOpenElement(CLAY__CONFIG_WRAPPER( \
            Clay_ElementDeclaration, {.layer = true, __VA_ARGS__})); \
        Clay__CloseElement(); \
        Focal_LayerLayout_closeMemo(); \
    } while (0)

#define FOCAL_LAYER_RETAIN(elementId, ...) \
    do { \
        Focal_LayerLayout_openRetained(elementId); \
        Clay__ConfigureOpenElement(CLAY__CONFIG_WRAPPER( \
            Clay_ElementDeclaration, {.layer = true, __VA_ARGS__})); \
        Clay__CloseElement(); \
        Focal_LayerLayout_closeMemo(); \
    } while (0)

#endif
