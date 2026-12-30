#ifndef FOCAL_ASSETS_H
#define FOCAL_ASSETS_H

#include "clay.h"
#include "x70_glyphs.h"
#include "x70_vectors.h"
#include "focal_display_list.h"

struct Focal_Asset {
    unsigned int id, size;
};

/* A vector the layout draws: its ID, its height and the paint set it draws
 * with (0 when its ID supplies its own colors). */
/* An image's atlas key: its ID, its display height (size) and width, and
 * its stock place's paint set. Width 0 takes the artwork's measured width. */
struct Focal_VectorAsset {
    unsigned int id, size;
    unsigned char paint_set;
    unsigned short width;
};

struct Focal_LayoutAssets {
    struct Focal_Asset glyphs[X70_GLYPHS_MAX];
    struct Focal_VectorAsset vectors[X70_VECTORS_MAX];
    unsigned int glyph_count, vector_count;
};

/* Glyph and vector discovery shared by whole-screen layouts and row cells.
 * A collector adds each glyph and vector once to `assets` when given, and
 * each glyph missing from the atlas to `wants` when given. */
struct Focal_Collector {
    struct x70_glyphs *glyphs;
    struct Focal_LayoutAssets *assets;
    struct x70_glyph_wants *wants;
    int overflow, missing;
    /* Optional logical->physical scale (0 or 1.0 when unscaled). When set, glyphs are
     * requested and measured at physical size to match native-viewport draw_text. */
    float scale_x, scale_y;
    unsigned short glyph_slots[X70_GLYPHS_MAX * 2];
};

/* Start collecting, keeping the assets already in `assets`. */
void Focal_Collector_begin(struct Focal_Collector *collector,
                           struct x70_glyphs *glyphs,
                           struct Focal_LayoutAssets *assets,
                           struct x70_glyph_wants *wants);
/* Measure the layout on the current Clay context through the collector,
 * which discovers the glyphs measured text uses. */
void Focal_Collector_measure(struct Focal_Collector *collector);
/* Layout hooks (Focal_LayerLayoutHooks) over a collector: measure text,
 * noting glyphs whose metrics are missing, and add the glyphs and vectors a
 * text or image item draws. */
Clay_Dimensions Focal_Collector_measureText(Clay_StringSlice text,
                                             Clay_TextElementConfig *config,
                                             void *collector);
/* A glyph's ink columns at `size`, in the units measureText answers: 1, or 0 with nothing written
 * while the atlas does not hold the glyph (which then counts as an estimate). */
int Focal_Collector_glyphBounds(struct Focal_Collector *collector, unsigned int code,
                                unsigned int size, int *left, unsigned int *width);
/* Missing-glyph estimate count (Focal_LayerLayoutHooks.estimated). */
int Focal_Collector_estimated(void *collector);
void Focal_Collector_item(const struct Focal_DLItem *item, const char *text,
                          void *collector);
/* Add the glyphs and vectors that `commands` draw. */
void Focal_Collector_commands(struct Focal_Collector *collector,
                              Clay_RenderCommandArray commands);
/* Finish a layout on the current Clay context: measure with the glyph
 * metrics again, and drop estimates when a glyph's metrics were missing.
 * Return -1 when the assets overflowed. */
int Focal_Collector_end(struct Focal_Collector *collector);

/* The app's artwork: how a batch of stock vectors is rasterized, which draw
 * in their own colors, and the page artwork allocation. */
struct Focal_Artwork {
    /* Rasterize the assets at `height` into `vectors`; 0 or <0. One call's
     * assets share a family: owned icons (outline sources and the 0xfe
     * namespace) or one stock resource namespace. A stock asset's paint set
     * is the place's three colors; 0 means the ID supplies its own. */
    int (*ensure)(struct x70_vectors *vectors, const struct Focal_VectorAsset *assets,
                  unsigned int count, unsigned int height);
    /* 1 when `id` drawn with `paint_set` keeps colors of its own (the RGBA
     * page atlas) rather than being one ink (the alpha icon atlas). */
    int (*colored)(unsigned int id, unsigned int paint_set);
    unsigned int budget_bytes;
    /* Page artwork cells a page prepare may rasterize per call; the rest
     * stay missing for the next frame. 0: every missing cell at once. */
    unsigned int cells_per_frame;
    /* Nonzero: a batch `ensure` refuses is retried icon by icon and the
     * refused ones stay missing, and so does page artwork still refused after
     * a repack; zero: the refusal fails the preparation. */
    unsigned int keep_failed_missing;
};

/* Optional work-boundary callback, after each completed batch. The caller
 * chooses whether preparation may yield to other tasks. */
typedef void (*Focal_AssetYieldFn)(void *context);

/* Requires the vector cache's rendering context; zero on success. */
int Focal_prepareLayoutVectors(const struct Focal_LayoutAssets *assets,
                               struct x70_vectors *vectors,
                               const struct Focal_Artwork *artwork,
                               Focal_AssetYieldFn yield, void *yield_context);

#endif
