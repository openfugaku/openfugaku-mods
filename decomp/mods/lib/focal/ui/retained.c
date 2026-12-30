/* Retained subtrees; the contract is in include/focal_retained.h. */
#include "focal_retained.h"
#include "ui_internal.h"

#include <string.h>

static int in_subtree(const struct Focal_LayerTree *tree, uint16_t index, uint16_t root)
{
    while (index < tree->count) {
        if (index == root) return 1;
        index = tree->layers[index].model.parent;
    }
    return 0;
}

static uint32_t derived_id(uint32_t retained_id, uint16_t index, uint16_t root)
{
    return index == root ? retained_id :
        Focal_childID(retained_id, index + 1u);
}

int Focal_retain(struct Focal_Retained *retained,
                  struct Focal_RetainedLayer *saved, uint16_t root,
                  uint32_t retained_id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    struct Focal_LayerTree *tree = ui->tree;
    const struct Focal_Layer *root_layer;
    uint16_t index, count = 0;
    if (retained->id || root >= tree->count || !retained_id ||
        Focal_Layer_find(tree, retained_id) != FOCAL_LAYER_NONE) return 0;
    for (index = 0; index < tree->count; ++index) {
        uint32_t renamed;
        if (!tree->layers[index].model.id || !in_subtree(tree, index, root)) continue;
        renamed = derived_id(retained_id, index, root);
        if (saved[index].owner || !renamed ||
            Focal_Layer_find(tree, renamed) != FOCAL_LAYER_NONE) return 0;
        ++count;
    }
    /* Preserve the state scopes before renaming their owning layers. */
    Focal_suspendSubtree(ui, root, retained_id);
    root_layer = &tree->layers[root];
    retained->root = root;
    retained->count = count;
    retained->x = root_layer->model.frame_x;
    retained->y = root_layer->model.frame_y;
    retained->width = root_layer->model.width;
    retained->height = root_layer->model.height;
    retained->id = retained_id;
    for (index = 0; index < tree->count; ++index) {
        uint16_t flags;
        if (!tree->layers[index].model.id || !in_subtree(tree, index, root)) continue;
        flags = tree->layers[index].model.flags;
        saved[index] = (struct Focal_RetainedLayer){
            tree->layers[index].model.id, retained_id, flags};
        tree->layers[index].model.id = derived_id(retained_id, index, root);
        Focal_Layer_setFlags(tree, index, flags & ~FOCAL_LAYER_INTERACTIVE);
    }
    return 1;
}

int Focal_Retained_restore(struct Focal_Retained *retained,
                            struct Focal_RetainedLayer *saved)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    struct Focal_LayerTree *tree = ui->tree;
    uint16_t index;
    if (!retained->id) return 0;
    /* A subtree removed with its parent: its slots and records are gone. */
    if (Focal_Layer_find(tree, retained->id) != retained->root) {
        Focal_Retained_dispose(retained, saved);
        return 0;
    }
    for (index = 0; index < tree->capacity; ++index) {
        if (saved[index].owner != retained->id) continue;
        tree->layers[index].model.id = saved[index].id;
        Focal_Layer_setFlags(tree, index, saved[index].flags);
        memset(&saved[index], 0, sizeof saved[index]);
    }
    Focal_resumeSubtree(ui, retained->id);
    memset(retained, 0, sizeof *retained);
    return 1;
}

void Focal_Retained_dispose(struct Focal_Retained *retained,
                             struct Focal_RetainedLayer *saved)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_LayerTree *tree = ui->tree;
    uint16_t index;
    if (retained->id) {
        if (Focal_Layer_find(tree, retained->id) == retained->root)
            Focal_Layer_remove(tree, retained->root);
        for (index = 0; index < tree->capacity; ++index)
            if (saved[index].owner == retained->id)
                memset(&saved[index], 0, sizeof saved[index]);
    }
    memset(retained, 0, sizeof *retained);
}

void Focal_Retained_declare(const struct Focal_Retained *retained, int16_t z)
{
    Clay_ElementId id = {.id = retained->id};
    if (!retained->id) return;
    FOCAL_LAYER_RETAIN(id, .layout = {.sizing = {CLAY_SIZING_FIXED(retained->width),
                                               CLAY_SIZING_FIXED(retained->height)}},
                     .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                  .offset = {retained->x, retained->y},
                                  .zIndex = z});
}
