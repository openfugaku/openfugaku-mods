#ifndef LAYER_GL_TEST_SCENE_H
#define LAYER_GL_TEST_SCENE_H

/* Host fixtures for batches built from layer trees: a tree in its own arena,
 * and items written in 1/8 pixel units. */

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "focal_layer_gl.h"

#define SCENE_LAYERS 16
#define SCENE_ITEMS 256
#define SCENE_TEXT 256

#define PX(value) ((value) * FOCAL_DL_SUBPIXEL)
#define RGBA(red, green, blue, alpha) \
    ((uint32_t)(red) | (uint32_t)(green) << 8 | (uint32_t)(blue) << 16 | \
     (uint32_t)(alpha) << 24)

struct scene {
    struct Focal_DLArena arena;
    struct Focal_DLItem items[SCENE_ITEMS];
    char text[SCENE_TEXT];
    struct Focal_Layer layers[SCENE_LAYERS];
    struct Focal_DLSpan *compact[SCENE_LAYERS];
    struct Focal_LayerTree tree;
};

static inline void scene_init(struct scene *scene)
{
    memset(scene, 0, sizeof *scene);
    Focal_DLArena_init(&scene->arena, scene->items, SCENE_ITEMS,
                      scene->text, SCENE_TEXT);
    Focal_LayerTree_init(&scene->tree, scene->layers, SCENE_LAYERS,
                        &scene->arena, scene->compact);
}

static inline void scene_begin(struct Focal_DLWriter *writer, struct scene *scene)
{
    Focal_DLWriter_begin(writer, &scene->arena);
}

/* Append an item whose box is in 1/8 pixel units; return it. */
static inline struct Focal_DLItem *scene_item(struct Focal_DLWriter *writer,
                                             enum Focal_DLOp op, int in_frame,
                                             int x, int y, int w, int h,
                                             uint32_t rgba)
{
    struct Focal_DLItem *item = Focal_DL_write(writer, op);
    assert(item);
    if (in_frame) item->op |= FOCAL_DL_IN_FRAME;
    item->x = (int16_t)x;
    item->y = (int16_t)y;
    item->w = (int16_t)w;
    item->h = (int16_t)h;
    item->rgba = rgba;
    return item;
}

/* Close the writer as layer `index`'s display list. */
static inline void scene_end(struct Focal_DLWriter *writer, struct scene *scene,
                             uint16_t index)
{
    struct Focal_DLSpan span;
    assert(!Focal_DLWriter_end(writer, &span));
    Focal_Layer_setContent(&scene->tree, index, span);
}

#endif
