#ifndef FOCAL_FLUID_MOTION_HOST_H
#define FOCAL_FLUID_MOTION_HOST_H

/* A toolkit for checks of Fluid Kit's springs, which are animations of an
 * owned layer on Focal's table. The host lays out one owned layer, and each
 * frame it presents commits the table, steps it to the frame's time and
 * commits again (Focal_animationHostDraw), as the runtime does. A
 * check's body runs in the toolkit's context, so it asks for flights as an
 * owner would. */

#include "../../ui/tests/animation_host.h"
#include "utest.h"

#include <stdlib.h>

#define HOST_LAYERS 8u
#define HOST_ITEMS 64u
#define HOST_TEXT_BYTES 64u
#define HOST_ELEMENTS 32u

static struct Focal_DLItem host_items[HOST_ITEMS];
static char host_text[HOST_TEXT_BYTES];
static struct Focal_Layer host_layers[HOST_LAYERS];
static struct Focal_DLSpan *host_compact[HOST_LAYERS];
static struct Focal_DLArena host_arena;
static struct Focal_LayerTree host_tree;
static struct Focal_LayerMemo host_roots[HOST_LAYERS];
static struct Focal_Owner host_owners[HOST_LAYERS];
static struct Focal_UI *host_ui;
static void *host_storage, *host_clay;

static void *host_allocate(unsigned int bytes) { return malloc(bytes); }
static void host_release(void *block) { free(block); }

/* The owned layer the springs under check belong to. */
static uint32_t host_layer(void) { return CLAY_ID("stage").id; }

static void host_page(const void *props)
{
    (void)props;
    FOCAL_LAYER(CLAY_ID("stage"), .layout = {
        .sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(40)}}) {}
    Focal_own(host_layer(), 0, 0, 0, host_owners);
}

/* A fresh toolkit whose stage layer has its owner. */
static int host_start(void)
{
    struct Focal_LayerLayoutHooks hooks = {0};
    uint16_t root;
    Focal_DLArena_init(&host_arena, host_items, HOST_ITEMS, host_text, HOST_TEXT_BYTES);
    Focal_LayerTree_init(&host_tree, host_layers, HOST_LAYERS, &host_arena, host_compact);
    root = Focal_Layer_add(&host_tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&host_tree, root, 0, 0, 200, 200);
    if (!host_clay) host_clay = malloc(Focal_LayerLayout_memorySize(HOST_ELEMENTS));
    if (!host_storage) host_storage = calloc(1, Focal_storageSize());
    host_ui = Focal_create(host_storage, Focal_storageSize());
    if (!host_ui || Focal_init(host_ui, &host_tree, host_owners, host_clay, HOST_ELEMENTS,
                               host_roots, &hooks))
        return 0;
    Focal_setAllocator(host_ui, host_allocate, host_release);
    Focal_frame(host_ui, host_page, 0, 1, 0.0);
    return !Focal_error(host_ui) && Focal_Layer_find(&host_tree, host_layer()) != FOCAL_LAYER_NONE;
}

/* Present the frame for `now_ms`: what was asked for is committed, the draw
 * steps to that time, and the toolkit reads what it showed. */
static void host_frame(double now_ms)
{
    (void)Focal_frame(host_ui, host_page, 0, 1, now_ms);
    (void)Focal_animationHostDraw(host_ui, &host_tree, now_ms);
}

/* A check whose body runs in the toolkit's context. */
#define MOTION_UTEST(SET, NAME) \
    static void SET##_##NAME##_body(int *utest_result); \
    static void SET##_##NAME##_step(void *result) { SET##_##NAME##_body(result); } \
    UTEST(SET, NAME) \
    { \
        ASSERT_TRUE(host_start()); \
        Focal_step(host_ui, SET##_##NAME##_step, utest_result); \
        EXPECT_FALSE(Focal_error(host_ui)); \
    } \
    static void SET##_##NAME##_body(int *utest_result)

#endif
