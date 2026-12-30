#include "focal_transition.h"
#include "focal_components.h"
#include <assert.h>
#include <math.h>

#include "utest.h"

static int *check_result;

static void close_to(float value, float expected)
{
    int *utest_result = check_result;
    ASSERT_TRUE(fabsf(value - expected) < 0.001f);
}

UTEST(push_transition, push_geometry_drives_layers)
{
    check_result = utest_result;
    const struct Focal_Theme *theme = &Focal_Theme_x100vi;
    const struct Focal_PushStyle sheet = {theme->push_sheet_scrim.a / 255.0f,
        theme->push_sheet_scale, theme->push_sheet_drop};
    const struct Focal_PushStyle page = {theme->push_sheet_scrim.a / 255.0f, 1, 0};
    const struct Focal_PushStyle popup = {theme->popup_scrim.a / 255.0f, 1, 0};

    struct Focal_PushValues half = Focal_PushValues(&sheet, 0.5f, 652, 480);
    close_to(half.front_x, 326);
    close_to(half.underneath_scale, 0.96f);
    close_to(half.underneath_y, 7.2f);
    close_to(half.scrim, 0.2f);

    struct Focal_Layer layers[6];
    struct Focal_LayerTree tree;
    Focal_LayerTree_init(&tree, layers, 6, 0, 0);
    Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, 0, 0, 0, 720, 480);
    for (unsigned int i = 1; i < 6; ++i) {
        ASSERT_TRUE(Focal_Layer_add(&tree, 0, i + 1, 0) == i);
        Focal_Layer_setFrame(&tree, i, 0, 0, 720, 480);
    }
    /* underneath, front, shadow, scrim */
    const struct Focal_PushLayers targets = {1, 2, 3, 4};
    Focal_pushApply(&tree, &targets, &half);
    struct Focal_LayerMap map;
    Focal_Layer_contentMap(&tree, 1, &map);
    close_to(map.x, 14.4f);
    close_to(map.y, 16.8f);
    close_to(map.scale_x, 0.96f);
    close_to(layers[2].model.position_x, layers[3].model.position_x);
    close_to(layers[4].model.opacity, 0.2f);

    struct Focal_PushValues stack = Focal_PushValues(&page, 0.5f, 720, 480);
    close_to(stack.front_x, 360);
    close_to(stack.underneath_x, 0);
    close_to(stack.underneath_scale, 1);
    close_to(stack.scrim, 0.2f);
    Focal_pushApply(&tree, &targets, &stack);
    Focal_Layer_contentMap(&tree, 1, &map);
    close_to(map.x, 0);
    close_to(map.y, 0);
    close_to(map.scale_x, 1);
    close_to(layers[4].model.opacity, 0.2f);
    for (unsigned int presented = 0; presented < 2; ++presented) {
        struct Focal_PushValues values = Focal_PushValues(&page, (float)presented, 720, 480);
        close_to(values.scrim, 0.4f * presented);
        close_to(values.underneath_x, 0);
        close_to(values.underneath_y, 0);
        close_to(values.underneath_scale, 1);
    }

    /* A push over an opaque page darkens that page in the scrim's place. */
    struct Focal_PushState state = {0};
    const struct Focal_PushLayers dimming = {1, 2, 3, 1, 1};
    Focal_Layer_setOpacity(&tree, 4, 0.0f);
    for (unsigned int step = 0; step <= 10; ++step) {
        const float progress = step <= 5 ? (float)step / 5.0f : (float)(10 - step) / 5.0f;
        struct Focal_PushValues values = Focal_PushValues(&page, progress, 720, 480);
        Focal_pushApply(&tree, &dimming, &values);
        ASSERT_EQ((int)(0.4f * progress * 255.0f + 0.5f), (int)layers[1].model.dim);
        ASSERT_EQ(0, (int)layers[2].model.dim);
        close_to(layers[4].model.opacity, 0);
        close_to(layers[1].model.opacity, 1);
        Focal_pushObserve(&state, &tree, &dimming, 1, 1, progress, &values);
        ASSERT_LT(fabsf(state.values.scrim - 0.4f * progress), 0.002f);
    }
    ASSERT_EQ(0, (int)layers[1].model.dim);

    struct Focal_PushValues popup_values = Focal_PushValues(&popup, 0.5f, 300, 480);
    Focal_pushApply(&tree, &targets, &popup_values);
    Focal_Layer_contentMap(&tree, 1, &map);
    close_to(map.x, 0);
    close_to(map.y, 0);
    close_to(map.scale_x, 1);

    struct Focal_PushValues closed = Focal_PushValues(&sheet, -0.2f, 652, 480);
    close_to(closed.front_x, 652);
    close_to(closed.scrim, 0);
    close_to(closed.underneath_scale, 1);
    struct Focal_PushValues open = Focal_PushValues(&sheet, 1.2f, 652, 480);
    close_to(open.front_x, 0);
    close_to(open.underneath_scale, 0.92f);
    close_to(open.underneath_y, 14.4f);
    close_to(open.scrim, 0.4f);
}

UTEST_MAIN()
