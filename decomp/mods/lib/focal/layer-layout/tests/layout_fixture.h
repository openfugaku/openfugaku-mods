#ifndef FOCAL_TEST_LAYOUT_FIXTURE_H
#define FOCAL_TEST_LAYOUT_FIXTURE_H

/* Layout checks: conversion of a layer's Clay commands (a), reconcile of its
 * inline sublayers (b), root sublayers (c), hosted layers (d), overflow (e),
 * and the Clay context contract (f). Glyphs are the stand-ins in
 * glyph_stubs.c: a 6-pixel glyph advancing 8 pixels, so "Hi" measures 12
 * pixels wide at font size 10. */
#include "focal_layer_layout.h"
#include "x70_glyphs.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

#define LAYERS 16
#define TEXT_BYTES 512
#define LAYOUT_ELEMENTS 128

static struct Focal_DLItem *items;
static void *layout_memory;
static char text[TEXT_BYTES];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_LayerLayout layout;
static int collected_texts, collected_images;
static struct x70_glyphs glyph_cache;
static int *expect_result;

#define EXPECT(condition, ...) do { \
    int *utest_result = expect_result; \
    EXPECT_TRUE(condition); \
} while (0)

#define EXPECT_VALUE(condition) do { \
    if (!(condition)) *expect_result = UTEST_TEST_FAILURE; \
} while (0)

static void collect(const struct Focal_DLItem *item, const char *chars,
                    void *context)
{
    (void)chars;
    (void)context;
    if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT) ++collected_texts;
    else if (FOCAL_DL_OP(item) == FOCAL_DL_IMAGE) ++collected_images;
}

/* A fresh context, tree and arena of `item_capacity` items. */
static void setup(uint32_t item_capacity)
{
    glyph_cache.tracking = X70_STOCK_FONT_TRACKING;
    struct Focal_LayerLayoutHooks hooks = {
        Focal_LayerLayout_measureGlyphs, &glyph_cache, collect, 0,
    };
    uint32_t bytes = Focal_LayerLayout_memorySize(LAYOUT_ELEMENTS);
    free(layout_memory);
    free(items);
    layout_memory = malloc(bytes);
    items = malloc(item_capacity * sizeof *items);
    memset(layers, 0, sizeof layers);
    memset(roots, 0, sizeof roots);
    Focal_DLArena_init(&arena, items, item_capacity, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    /* Layer 0 is the root of the tree, as the toolkit's root layer is. */
    Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    EXPECT(layout_memory && items, "allocation");
    EXPECT(Focal_LayerLayout_init(&layout, &tree, layout_memory, LAYOUT_ELEMENTS,
                                 roots, &hooks) == 0, "init");
    collected_texts = collected_images = 0;
}

static int run(uint16_t index, Focal_LayerComponent component, const void *props)
{
    return Focal_LayerLayout_run(&layout, index, component, props);
}

static uint16_t add_layer(uint32_t id, float x, float y, float w, float h)
{
    uint16_t index = Focal_Layer_add(&tree, 0, id, 0);
    EXPECT_VALUE(index != FOCAL_LAYER_NONE);
    Focal_Layer_setFrame(&tree, index, x, y, w, h);
    return index;
}

static const struct Focal_DLItem *item_of(uint16_t index, unsigned int i)
{
    const struct Focal_Layer *layer = &tree.layers[index];
    return &arena.items[layer->model.content.first + i];
}

#endif
