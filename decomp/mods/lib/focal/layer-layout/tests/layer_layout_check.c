#include "layout_fixture.h"

static void expect_ops(uint16_t index, const enum Focal_DLOp *ops,
                       unsigned int count, const char *name)
{
    unsigned int i;
    (void)name;
    EXPECT(tree.layers[index].model.content.count == count,
           "%s: %u items, want %u", name, tree.layers[index].content.count, count);
    for (i = 0; i < count && i < tree.layers[index].model.content.count; ++i)
        EXPECT(FOCAL_DL_OP(item_of(index, i)) == ops[i],
               "%s: item %u op %d, want %d", name, i,
               (int)FOCAL_DL_OP(item_of(index, i)), (int)ops[i]);
}

static void expect_box(const struct Focal_DLItem *item, int x, int y, int w,
                       int h, const char *name)
{
    (void)name;
    EXPECT(item->x == x && item->y == y && item->w == w && item->h == h,
           "%s: box %d,%d %dx%d in eighths", name, item->x, item->y,
           item->w, item->h);
}

/* ---- (a) conversion ---------------------------------------------------- */

static const struct Focal_LayerShadow shadow = {{10, 20, 30, 128}, 4, 3};

static void scene_custom(const void *props)
{
    (void)props;
    FOCAL_LAYER(CLAY_ID("custom-layer"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(50), CLAY_SIZING_FIXED(30)},
                   .padding = CLAY_PADDING_ALL(3)}) {
        unsigned char payload[] = {1, 2, 0, 255};
        void *data = Focal_LayerLayout_custom(7, payload, sizeof payload);
        memset(payload, 0, sizeof payload);
        CLAY(CLAY_ID("custom-content"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(10)}},
            .custom = {.customData = data}}) {}
    }
}

UTEST(layer_layout, custom_element)
{
    uint16_t page, child;
    const struct Focal_DLItem *item;
    expect_result = utest_result;
    setup(64);
    page = add_layer(2, 10, 20, 100, 100);
    EXPECT(run(page, scene_custom, 0) == 0, "custom layout");
    child = Focal_Layer_find(&tree, CLAY_ID("custom-layer").id);
    EXPECT(child != FOCAL_LAYER_NONE, "custom layer exists");
    if (child == FOCAL_LAYER_NONE || tree.layers[child].model.content.count != 1) {
        EXPECT(0, "custom layer has one item");
        return;
    }
    item = item_of(child, 0);
    EXPECT(FOCAL_DL_OP(item) == FOCAL_DL_CUSTOM, "custom opcode");
    expect_box(item, 24, 24, 160, 80, "custom box in layer coordinates");
    const unsigned char expected[] = {1, 2, 0, 255};
    EXPECT(item->arg == 7 && Focal_DL_customSize(item) == sizeof expected && item->c == 0 &&
           memcmp(Focal_DL_customPayload(&arena, item), expected, sizeof expected) == 0,
           "custom bytes copied during declaration");
}

struct paint_probe {
    unsigned int count;
    Clay_Color from;
    int invalid_box;
};
static int paint_declaring, paint_calls;

static void paint_runs(struct Focal_LayerPainter *painter, const void *context)
{
    const struct paint_probe *probe = context;
    EXPECT(!paint_declaring, "callback runs during conversion, not declaration");
    ++paint_calls;
    const Clay_Color to = {40, 50, 60, 128};
    for (unsigned int i = 0; i < probe->count; ++i)
        Focal_LayerPainter_fill(painter,
            (Clay_BoundingBox){probe->invalid_box ? 5000 : 1.25f, 2.5f, 4.5f, 6.25f},
            probe->from, i == 1 || i == 2 ? to : probe->from, i == 1);
}

static void scene_paint(const void *context)
{
    paint_declaring = 1;
    FOCAL_LAYER(CLAY_ID("paint-layer"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(50), CLAY_SIZING_FIXED(30)},
                   .padding = CLAY_PADDING_ALL(3)}) {
        CLAY(CLAY_ID("paint-runs"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(10)}},
            .custom = {.customData = Focal_LayerLayout_paint(paint_runs, context, sizeof(struct paint_probe))},
        }) {}
    }
    paint_declaring = 0;
}

UTEST(layer_layout, paint_callback_emits_native_items_in_element_coordinates)
{
    expect_result = utest_result;
    setup(256);
    struct paint_probe probe = {200, {10, 20, 30, 255}, 0};
    paint_calls = 0;
    EXPECT(Focal_LayerLayout_paint(paint_runs, &probe, sizeof probe) == 0, "no painter outside a pass");
    uint16_t page = add_layer(2, 10, 20, 100, 100);
    EXPECT(run(page, scene_paint, &probe) == 0, "more runs than Clay's element limit fit");
    const uint16_t child = Focal_Layer_find(&tree, CLAY_ID("paint-layer").id);
    EXPECT(paint_calls == 1, "one callback for one custom element");
    EXPECT(tree.layers[child].model.content.count == 200, "each fill writes a native item");
    const struct Focal_DLItem *rect = item_of(child, 0);
    EXPECT(FOCAL_DL_OP(rect) == FOCAL_DL_RECT && rect->rgba == 0xff1e140au &&
           rect->arg == 0 && rect->a == 0 && rect->b == 0 && rect->c == 0,
           "equal colors become an ordinary square rectangle");
    expect_box(rect, 34, 44, 36, 50, "custom-element local offset, relative to its layer");
    const struct Focal_DLItem *across = item_of(child, 1), *down = item_of(child, 2);
    EXPECT(FOCAL_DL_OP(across) == FOCAL_DL_GRADIENT && across->rgba == rect->rgba &&
           across->arg == 0x803c3228u && across->c == FOCAL_DL_GRADIENT_ACROSS,
           "horizontal gradient uses existing fields");
    EXPECT(FOCAL_DL_OP(down) == FOCAL_DL_GRADIENT && down->arg == across->arg && down->c == 0,
           "vertical gradient uses existing fields");
    struct Focal_DLItem retained = *rect;
    probe.from = (Clay_Color){255, 0, 0, 255};
    EXPECT(memcmp(rect, &retained, sizeof retained) == 0 && paint_calls == 1,
           "retained content is independent of callback context");
    EXPECT(arena.text_used == 0, "no callback data retained in the byte buffer");
}

UTEST(layer_layout, paint_callback_overflow_preserves_previous_content)
{
    expect_result = utest_result;
    setup(16);
    struct paint_probe probe = {3, {10, 20, 30, 255}, 0};
    uint16_t page = add_layer(2, 0, 0, 100, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_paint, &probe) == 0, "initial painter fits");
    const uint16_t child = Focal_Layer_find(&tree, CLAY_ID("paint-layer").id);
    const uint32_t used = arena.items_used;
    struct Focal_DLItem retained = *item_of(child, 0);
    probe.count = 40;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_paint, &probe) == -1, "paint item overflow fails the pass");
    EXPECT(layout.error != 0 && arena.items_used == used && tree.layers[child].model.content.count == 3,
           "overflow rolls back the new items");
    EXPECT(memcmp(item_of(child, 0), &retained, sizeof retained) == 0,
           "previous retained paint survives");
    probe.count = 1;
    probe.invalid_box = 1;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_paint, &probe) == -1 && layout.error != 0,
           "unrepresentable local coordinates fail the pass");
    EXPECT(arena.items_used == used && tree.layers[child].model.content.count == 3,
           "coordinate failure also rolls back");
}

static void paint_custom_and_fill(struct Focal_LayerPainter *painter, const void *context)
{
    Focal_LayerPainter_custom(painter, 123, context, 4);
    Focal_LayerPainter_roundedFill(painter, (Clay_Color){10, 20, 30, 128},
        (Clay_CornerRadius){.topLeft = 12.125f, .topRight = 2.25f,
                           .bottomLeft = 7.5f, .bottomRight = 16.875f});
}

static void scene_custom_and_fill(const void *props)
{
    (void)props;
    unsigned char payload[] = {10, 20, 30, 40};
    FOCAL_LAYER(CLAY_ID("painted"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(80), CLAY_SIZING_FIXED(40)}},
        .custom = {.customData = Focal_LayerLayout_paint(paint_custom_and_fill, payload, sizeof payload)}) {}
    memset(payload, 0, sizeof payload);
}

UTEST(layer_layout, callback_custom_and_rounded_fill_preserve_order)
{
    expect_result = utest_result;
    setup(64);
    const uint16_t page = add_layer(2, 0, 0, 100, 100);
    EXPECT(run(page, scene_custom_and_fill, 0) == 0, "custom and fill layout");
    const uint16_t painted = Focal_Layer_find(&tree, CLAY_ID("painted").id);
    EXPECT(painted != FOCAL_LAYER_NONE, "painted layer exists");
    if (painted == FOCAL_LAYER_NONE || tree.layers[painted].model.content.count != 2) {
        EXPECT(0, "custom command precedes rounded fill");
        return;
    }
    const struct Focal_DLItem *custom = item_of(painted, 0), *fill = item_of(painted, 1);
    const unsigned char expected[] = {10, 20, 30, 40};
    EXPECT(FOCAL_DL_OP(custom) == FOCAL_DL_CUSTOM && custom->arg == 123 &&
        memcmp(Focal_DL_customPayload(&arena, custom), expected, sizeof expected) == 0,
        "callback context copied and custom bytes retained");
    EXPECT(FOCAL_DL_OP(fill) == FOCAL_DL_RECT && fill->rgba == 0x801e140au &&
        fill->arg == 0x1108020cu, "regular fill color and radii");
    EXPECT((custom->op & FOCAL_DL_IN_FRAME) && (fill->op & FOCAL_DL_IN_FRAME), "frame decorations");
    expect_box(custom, 0, 0, 640, 320, "custom bounds");
    expect_box(fill, 0, 0, 640, 320, "fill bounds");
}

/* A frame with a background and a rounded corner, a text line, an image with
 * a tint, a clipped element with an overflowing child, a shadow, an
 * interactive and focusable element, an inline sublayer and a tail. */
static void scene_a(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("a-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = {20, 24, 30, 255}, .cornerRadius = CLAY_CORNER_RADIUS(8)}) {
        CLAY_TEXT(CLAY_STRING("Hi"), CLAY_TEXT_CONFIG({.fontSize = 10,
            .textColor = {255, 255, 255, 255}, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        CLAY(CLAY_ID("a-image"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(20)}},
            .image = {.imageData = (void *)0x2a},
            .backgroundColor = {255, 0, 0, 128}}) {}
        CLAY(CLAY_ID("a-clip"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(50), CLAY_SIZING_FIXED(20)}},
            .backgroundColor = {0, 0, 255, 255}, .clip = {.horizontal = true}}) {
            CLAY(CLAY_ID("a-inner"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(80), CLAY_SIZING_FIXED(10)}},
                .backgroundColor = {0, 255, 0, 255}}) {}
        }
        CLAY(CLAY_ID("a-shadow"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(10)}},
            .custom = {.customData = (void *)&shadow}}) {}
        CLAY(CLAY_ID("a-hit"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(10)}},
            .interactive = true, .focusable = true}) {}
        FOCAL_LAYER(CLAY_ID("a-child"),
                  .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
                  .backgroundColor = {9, 9, 9, 255}) {
            CLAY(CLAY_ID("a-child-item"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(5), CLAY_SIZING_FIXED(5)}},
                .backgroundColor = {1, 2, 3, 255}}) {}
        }
        CLAY(CLAY_ID("a-tail"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(5)}},
            .backgroundColor = {5, 5, 5, 255}}) {}
    }
}

/* A clipped scroll container whose children are shifted by its child offset. */
static void scene_scroll(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("s-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .clip = {.vertical = true, .childOffset = {0, -15}}}) {
        CLAY(CLAY_ID("s-row"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(20)}},
            .backgroundColor = {7, 7, 7, 255}}) {}
        CLAY(CLAY_ID("s-row2"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(20)}},
            .backgroundColor = {8, 8, 8, 255}}) {}
    }
}

UTEST(layer_layout, conversion)
{
    expect_result = utest_result;
    static const enum Focal_DLOp page_ops[] = {
        FOCAL_DL_RECT, FOCAL_DL_TEXT, FOCAL_DL_IMAGE, FOCAL_DL_CLIP_PUSH,
        FOCAL_DL_RECT, FOCAL_DL_RECT, FOCAL_DL_CLIP_POP, FOCAL_DL_SHADOW,
        FOCAL_DL_HIT, FOCAL_DL_FOCUS, FOCAL_DL_SUBLAYER, FOCAL_DL_RECT,
    };
    static const enum Focal_DLOp child_ops[] = {FOCAL_DL_RECT, FOCAL_DL_RECT};
    static const enum Focal_DLOp scroll_ops[] = {
        FOCAL_DL_CLIP_PUSH, FOCAL_DL_RECT, FOCAL_DL_RECT, FOCAL_DL_CLIP_POP,
    };
    uint16_t page, child, scroll;
    const struct Focal_DLItem *item;
    uint32_t hit_id = CLAY_ID("a-hit").id;
    uint32_t child_id = CLAY_ID("a-child").id;

    setup(256);
    page = add_layer(2, 10, 20, 200, 120);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_a, 0) == 0, "scene a: %d", layout.error);
    EXPECT(layout.laid_out == 1, "laid out %u", layout.laid_out);
    child = Focal_Layer_find(&tree, child_id);
    EXPECT(child != FOCAL_LAYER_NONE, "inline child declared");
    EXPECT(child != FOCAL_LAYER_NONE && tree.layers[child].model.parent == page,
           "inline child under the page");
    EXPECT(child != FOCAL_LAYER_NONE &&
           (tree.layers[child].model.flags & FOCAL_LAYER_INLINE), "inline flag");
    expect_ops(page, page_ops, sizeof page_ops / sizeof page_ops[0], "page");
    if (tree.layers[page].model.content.count != sizeof page_ops / sizeof page_ops[0])
        return;

    /* The frame's rectangle is the page's content, not its frame: only the
     * layer's own element is frame decoration. */
    item = item_of(page, 0);
    EXPECT(!(item->op & FOCAL_DL_IN_FRAME), "page background is content");
    EXPECT(item->arg == 0x08080808u, "corner radii %08x", item->arg);
    expect_box(item, 0, 0, 1600, 960, "frame rectangle");
    item = item_of(page, 1);
    expect_box(item, 0, 0, 96, 80, "text");
    EXPECT(Focal_DL_text(&arena, item)[0] == 'H' && item->b == 10 &&
           item->rgba == 0xffffffffu, "text bytes, size, colour");
    item = item_of(page, 2);
    EXPECT(item->arg == 0x2au, "image id %u", item->arg);
    EXPECT(item->rgba == 0x800000ffu, "image tint %08x", item->rgba);
    expect_box(item, 0, 80, 320, 160, "image");
    item = item_of(page, 3);
    expect_box(item, 0, 240, 400, 160, "clip push");
    item = item_of(page, 4);
    EXPECT(item->rgba == 0xffff0000u, "clip rectangle colour");
    item = item_of(page, 5);
    expect_box(item, 0, 240, 640, 80, "clipped child");
    item = item_of(page, 7);
    EXPECT(item->a == 4 && item->arg == 3 && item->rgba == 0x801e140au,
           "shadow radius, offset, colour");
    expect_box(item, 0, 400, 240, 80, "shadow");
    item = item_of(page, 8);
    EXPECT(item->arg == hit_id, "hit region element %08x", item->arg);
    expect_box(item, 0, 480, 240, 80, "hit region");
    EXPECT(item_of(page, 9)->arg == hit_id, "focus region element");
    item = item_of(page, 10);
    EXPECT(item->arg == child, "sublayer names child %u, got %u", child, item->arg);
    item = item_of(page, 11);
    expect_box(item, 0, 720, 80, 40, "tail");

    /* The child's frame is its box relative to the page's box. */
    EXPECT(tree.layers[child].model.frame_x == 0 && tree.layers[child].model.frame_y == 70 &&
           tree.layers[child].model.width == 20 && tree.layers[child].model.height == 20,
           "child frame %g,%g %gx%g", tree.layers[child].frame_x,
           tree.layers[child].frame_y, tree.layers[child].width,
           tree.layers[child].height);
    expect_ops(child, child_ops, 2, "child");
    item = item_of(child, 0);
    EXPECT(item->op & FOCAL_DL_IN_FRAME, "child decoration is frame");
    EXPECT(item->rgba == 0xff090909u, "child decoration colour");
    expect_box(item, 0, 0, 160, 160, "child decoration");
    /* The child's item is relative to the child's box, not the page's. */
    expect_box(item_of(child, 1), 0, 0, 40, 40, "child item");
    EXPECT(!(item_of(child, 1)->op & FOCAL_DL_IN_FRAME), "child item is content");

    /* Both text and image are collected, once each; the child adds none. */
    EXPECT(collected_texts == 1 && collected_images == 1,
           "collected %d texts, %d images", collected_texts, collected_images);

    /* A scroll container's children carry the scroll offset. */
    scroll = add_layer(3, 0, 0, 100, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(scroll, scene_scroll, 0) == 0, "scroll run");
    expect_ops(scroll, scroll_ops, sizeof scroll_ops / sizeof scroll_ops[0],
               "scroll");
    if (tree.layers[scroll].model.content.count == 4) {
        expect_box(item_of(scroll, 1), 0, -120, 240, 160, "scrolled row");
        expect_box(item_of(scroll, 2), 0, 40, 240, 160, "second row");
    }
}

/* An element floating at Clay's root belongs to the pass's own layer. */
static void scene_root_float(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("root-float"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(8)}},
        .backgroundColor = {255, 255, 255, 255},
        .floating = {.offset = {.x = 32}, .attachTo = CLAY_ATTACH_TO_ROOT},
    }) {}
}

UTEST(layer_layout, root_float)
{
    expect_result = utest_result;
    static const enum Focal_DLOp ops[] = {FOCAL_DL_RECT};
    uint16_t page = add_layer(4, 0, 0, 96, 48);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_root_float, 0) == 0, "root float run");
    expect_ops(page, ops, 1, "root float");
    if (tree.layers[page].model.content.count == 1)
        expect_box(item_of(page, 0), 256, 0, 64, 64, "root float box");
}

static void scene_nested_root_layer(const void *props)
{
    (void)props;
    FOCAL_LAYER(CLAY_ID("scroll content"), .layout = {.sizing = {
        CLAY_SIZING_FIXED(48), CLAY_SIZING_FIXED(32)}}) {
        FOCAL_LAYER(CLAY_ID("floating menu"), .floating = {.attachTo = CLAY_ATTACH_TO_ROOT},
            .layout = {.sizing = {CLAY_SIZING_FIXED(24), CLAY_SIZING_FIXED(16)}}) {}
    }
}

UTEST(layer_layout, floating_layer_escapes_scroll_content)
{
    expect_result = utest_result;
    setup(64);
    uint16_t page = add_layer(4, 0, 0, 96, 48);
    Focal_LayerLayout_beginFrame(&layout);
    ASSERT_EQ(0, run(page, scene_nested_root_layer, 0));
    uint16_t menu = Focal_Layer_find(&tree, CLAY_ID("floating menu").id);
    ASSERT_NE(FOCAL_LAYER_NONE, menu);
    EXPECT_EQ(page, tree.layers[menu].model.parent);
    ASSERT_EQ(2u, tree.layers[page].model.content.count);
    EXPECT_EQ(menu, item_of(page, 1)->arg);
}

static void scene_icon_shadow(const void *props)
{
    FOCAL_LAYER(CLAY_ID("icon-frame"),
                .layout = {.sizing = {CLAY_SIZING_FIXED(32), CLAY_SIZING_FIXED(32)}}) {
        if (props) {
            CLAY(CLAY_ID("icon-shadow"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(48), CLAY_SIZING_FIXED(48)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {-8, -6}},
                .image = {.imageData = (void *)0x2a},
                .backgroundColor = {0, 0, 0, 128}}) {}
        }
    }
}

UTEST(layer_layout, icon_shadow_damage)
{
    expect_result = utest_result;
    setup(256);
    uint16_t page = add_layer(4, 0, 0, 96, 96);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_icon_shadow, &page) == 0, "lay out icon shadow");
    uint16_t icon = Focal_Layer_find(&tree, CLAY_ID("icon-frame").id);
    EXPECT(icon != FOCAL_LAYER_NONE && tree.layers[icon].model.halo == 10,
           "damage includes image padding and vertical drop");
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_icon_shadow, 0) == 0, "remove icon shadow");
    EXPECT(icon != FOCAL_LAYER_NONE && tree.layers[icon].model.halo == 0,
           "no extra damage once the shadow is gone");
}

/* A popup: a panel floating at Clay's root, declared inside a page layer,
 * holds a sublayer of choices. */
static void scene_root_float_layer(const void *props)
{
    (void)props;
    FOCAL_LAYER(CLAY_ID("float-page"), .layout = {.sizing = {
            CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {0, 0, 0, 255}) {
        CLAY(CLAY_ID("float-panel"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(24)},
                       .padding = {4, 4, 4, 4}},
            .backgroundColor = {25, 25, 25, 255},
            .floating = {.offset = {.x = 16, .y = 8}, .attachTo = CLAY_ATTACH_TO_ROOT},
        }) {
            FOCAL_LAYER(CLAY_ID("float-choices"), .layout = {.sizing = {
                    CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .backgroundColor = {255, 255, 255, 255}) {}
        }
    }
}

/* The panel's items are the pass's own layer's, so the choices are that
 * layer's sublayer, drawn after the panel's background, not the page's
 * sublayer drawn beneath it. */
UTEST(layer_layout, root_float_layer)
{
    expect_result = utest_result;
    static const enum Focal_DLOp pass_ops[] = {
        FOCAL_DL_SUBLAYER, FOCAL_DL_RECT, FOCAL_DL_SUBLAYER};
    static const enum Focal_DLOp page_ops[] = {FOCAL_DL_RECT};
    static const enum Focal_DLOp choices_ops[] = {FOCAL_DL_RECT};
    uint16_t pass = add_layer(4, 0, 0, 96, 48), page, choices;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(pass, scene_root_float_layer, 0) == 0, "run");
    page = Focal_Layer_find(&tree, CLAY_ID("float-page").id);
    choices = Focal_Layer_find(&tree, CLAY_ID("float-choices").id);
    EXPECT(page != FOCAL_LAYER_NONE && choices != FOCAL_LAYER_NONE, "declared");
    if (page == FOCAL_LAYER_NONE || choices == FOCAL_LAYER_NONE) return;
    EXPECT(tree.layers[page].model.parent == pass, "page parent");
    EXPECT(tree.layers[choices].model.parent == pass, "choices parent");
    expect_ops(pass, pass_ops, 3, "pass");
    expect_ops(page, page_ops, 1, "page");
    expect_ops(choices, choices_ops, 1, "choices");
    if (tree.layers[pass].model.content.count == 3) {
        EXPECT(item_of(pass, 0)->arg == page, "page drawn first");
        expect_box(item_of(pass, 1), 128, 64, 320, 192, "panel background");
        EXPECT(item_of(pass, 2)->arg == choices, "choices drawn over the panel");
    }
    EXPECT(tree.layers[choices].model.frame_x == 20.0f && tree.layers[choices].model.frame_y == 12.0f &&
           tree.layers[choices].model.width == 32.0f && tree.layers[choices].model.height == 16.0f,
           "choices frame");
}

/* ---- (b) reconcile ----------------------------------------------------- */

struct reconcile_props {
    int keep_a;
};

static void scene_reconcile(const void *props)
{
    const struct reconcile_props *p = props;
    CLAY(CLAY_ID("b-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        if (p->keep_a) {
            FOCAL_LAYER(CLAY_ID("b-a"),
                      .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}},
                      .backgroundColor = {1, 1, 1, 255}) {}
        }
        FOCAL_LAYER(CLAY_ID("b-b"),
                  .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
                  .backgroundColor = {2, 2, 2, 255}) {}
    }
}

UTEST(layer_layout, reconcile)
{
    expect_result = utest_result;
    struct reconcile_props with_a = {1}, without_a = {0};
    uint32_t a_id = CLAY_ID("b-a").id, b_id = CLAY_ID("b-b").id;
    uint16_t parent, b_before, b_after;

    setup(256);
    parent = add_layer(4, 0, 0, 100, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_reconcile, &with_a) == 0, "reconcile first pass");
    b_before = Focal_Layer_find(&tree, b_id);
    EXPECT(Focal_Layer_find(&tree, a_id) != FOCAL_LAYER_NONE, "first pass declares a");
    EXPECT(b_before != FOCAL_LAYER_NONE && tree.layers[b_before].model.frame_x == 10,
           "b sits after a");
    Focal_Layer_setBoundsOrigin(&tree, b_before, 3, 4);
    Focal_Layer_setOpacity(&tree, b_before, 0.5f);

    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_reconcile, &without_a) == 0, "reconcile second pass");
    EXPECT(Focal_Layer_find(&tree, a_id) == FOCAL_LAYER_NONE,
           "a is removed when no longer declared");
    b_after = Focal_Layer_find(&tree, b_id);
    EXPECT(b_after == b_before, "b keeps its slot: %u then %u", b_before, b_after);
    EXPECT(tree.layers[b_after].model.bounds_origin_x == 3 &&
           tree.layers[b_after].model.bounds_origin_y == 4,
           "b keeps its bounds origin");
    EXPECT(tree.layers[b_after].model.opacity == 0.5f, "b keeps its opacity");
    EXPECT(tree.layers[b_after].model.frame_x == 0, "b moves to its new place");
    EXPECT(tree.layers[b_after].model.content.count == 1, "b content is redrawn");
}

/* ---- (c) roots --------------------------------------------------------- */

static int root_runs;
static uint32_t root_seen;

struct root_child_props {
    uint32_t value;
};

static struct root_child_props root_child_a = {1}, root_child_b = {1};

static void scene_root(struct root_child_props props)
{
    ++root_runs;
    root_seen = props.value;
    FOCAL_LAYER(CLAY_ID("r-frame"),
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {4, 4, 4, 255}) {}
}
FOCAL_MEMOIZABLE(scene_root, struct root_child_props)

struct root_props {
    float width;
    const struct root_child_props *child;
};

static void scene_roots(const void *props)
{
    const struct root_props *p = props;
    /* Built on the stack and changed after it is declared: the memo layer
     * lays out from the copy taken at its declaration. */
    struct root_child_props child = *p->child;
    CLAY(CLAY_ID("c-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        FOCAL_LAYER_MEMO(CLAY_ID("c-root"), scene_root, &child,
                       .layout = {.sizing = {CLAY_SIZING_FIXED(p->width),
                                             CLAY_SIZING_FIXED(30)}});
    }
    child.value = 0xdeadu;
}

static void scene_no_root(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("c-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
}

static void scene_retained_root(const void *props)
{
    const struct root_props *p = props;
    CLAY(CLAY_ID("c-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        FOCAL_LAYER_RETAIN(CLAY_ID("c-root"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(p->width), CLAY_SIZING_FIXED(30)}});
    }
}

UTEST(layer_layout, roots)
{
    expect_result = utest_result;
    struct root_props props = {30.0f, &root_child_a};
    uint32_t root_id = CLAY_ID("c-root").id;
    uint16_t parent, root;

    setup(256);
    parent = add_layer(5, 0, 0, 200, 200);
    root_runs = 0;

    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_roots, &props) == 0, "roots first pass");
    root = Focal_Layer_find(&tree, root_id);
    EXPECT(root_runs == 1 && layout.laid_out == 2,
           "new root runs once: %d runs, %u laid out", root_runs, layout.laid_out);
    EXPECT(root != FOCAL_LAYER_NONE && tree.layers[root].model.width == 30 &&
           tree.layers[root].model.height == 30, "root box 30x30");
    EXPECT(root != FOCAL_LAYER_NONE && tree.layers[root].model.content.count == 1,
           "root content is its own pass's");

    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_roots, &props) == 0, "roots unchanged");
    EXPECT(root_runs == 1 && layout.laid_out == 1,
           "unchanged root does not run: %d runs, %u laid out",
           root_runs, layout.laid_out);
    EXPECT(Focal_Layer_find(&tree, CLAY_ID("r-frame").id) != FOCAL_LAYER_NONE,
           "cached root keeps its inline descendants");

    /* A new pointer with the same bytes is the same props. */
    props.child = &root_child_b;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_roots, &props) == 0, "roots same props");
    EXPECT(root_runs == 1, "props pointer change alone does not run: %d", root_runs);

    root_child_b.value = 2;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_roots, &props) == 0, "roots props changed");
    EXPECT(root_runs == 2 && layout.laid_out == 2,
           "props change runs the root: %d", root_runs);
    EXPECT(root_seen == 2, "the root lays out from its declared props: %u", root_seen);
    EXPECT(layout.props_used == 0 && layout.props_peak >= sizeof(struct root_child_props) &&
           layout.props_peak < FOCAL_LAYER_PROPS_BYTES,
           "props arena empty after the pass, peak %u", layout.props_peak);

    props.width = 40.0f;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_roots, &props) == 0, "roots size");
    EXPECT(root_runs == 3 && tree.layers[root].model.width == 40,
           "size change runs the root: %d", root_runs);

    uint16_t child = Focal_Layer_find(&tree, CLAY_ID("r-frame").id);
    struct Focal_DLSpan content = tree.layers[child].model.content;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_retained_root, &props) == 0, "retain existing root");
    EXPECT(root_runs == 3 && layout.laid_out == 1, "retaining does not invoke its component");
    EXPECT(Focal_Layer_find(&tree, CLAY_ID("r-frame").id) == child &&
           tree.layers[child].model.content.first == content.first &&
           tree.layers[child].model.content.count == content.count,
           "retaining preserves the subtree and its display lists");

    /* A root sublayer draws where it is declared: its parent's list names it
     * with a SUBLAYER item, and it is flagged inline. */
    {
        const struct Focal_Layer *p = &tree.layers[parent];
        unsigned int i, named = 0;
        for (i = 0; i < p->model.content.count; ++i) {
            const struct Focal_DLItem *item = item_of(parent, i);
            if (FOCAL_DL_OP(item) == FOCAL_DL_SUBLAYER && item->arg == root) ++named;
        }
        EXPECT(named == 1, "parent names the root sublayer once: %u", named);
        EXPECT(tree.layers[root].model.flags & FOCAL_LAYER_INLINE, "root sublayer is inline");
    }

    /* A pass that no longer declares it removes it. */
    props.width = 0.0f;
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_no_root, &props) == 0, "roots dropped");
    EXPECT(Focal_Layer_find(&tree, root_id) == FOCAL_LAYER_NONE,
           "undeclared root sublayer is removed");
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_retained_root, &props) != 0,
           "retaining a missing layer refuses instead of displaying an empty page");
}

/* Memo keys are the props bytes themselves: two props whose hashes collide
 * still lay out again, a root declared every pass runs on each pass, and the
 * memo store gives back the bytes of roots that are gone. */
struct pair_props {
    uint32_t first, second;
};

static int pair_runs;

static void pair_root(struct pair_props props)
{
    (void)props;
    ++pair_runs;
    CLAY(CLAY_ID("p-body"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
}
FOCAL_MEMOIZABLE(pair_root, struct pair_props)

struct pair_scene {
    struct pair_props props;
    int every_pass;
};

static void scene_pair(const void *props)
{
    const struct pair_scene *p = props;
    FOCAL_LAYER_MEMO_EVERY_PASS(CLAY_ID("p-root"), pair_root, &p->props, p->every_pass,
        .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}});
}

static uint32_t first_word_hash(uint32_t word)
{
    return (2166136261u ^ word) * 16777619u;
}

UTEST(layer_layout, memo_keys)
{
    expect_result = utest_result;
    /* FNV-1a over two words collides when the second words cancel the
     * difference the first words left. */
    struct pair_scene a = {{1u, 0u}, 0};
    struct pair_scene b = {{2u, first_word_hash(1u) ^ first_word_hash(2u)}, 0};
    uint16_t parent;

    EXPECT(Focal_LayerLayout_propsHash(&a.props, sizeof a.props) ==
           Focal_LayerLayout_propsHash(&b.props, sizeof b.props), "props hashes collide");
    setup(256);
    parent = add_layer(9, 0, 0, 100, 100);
    pair_runs = 0;
    EXPECT(run(parent, scene_pair, &a) == 0 && pair_runs == 1, "first layout");
    EXPECT(run(parent, scene_pair, &a) == 0 && pair_runs == 1, "same bytes skip");
    EXPECT(run(parent, scene_pair, &b) == 0 && pair_runs == 2,
           "colliding props lay out again: %d runs", pair_runs);
    EXPECT(run(parent, scene_pair, &b) == 0 && pair_runs == 2, "kept bytes are b's");

    b.every_pass = 1;
    EXPECT(run(parent, scene_pair, &b) == 0 && pair_runs == 3, "every pass runs");
    EXPECT(run(parent, scene_pair, &b) == 0 && pair_runs == 4, "every pass runs again");
    b.every_pass = 0;
    EXPECT(run(parent, scene_pair, &b) == 0 && pair_runs == 4,
           "an unchanged root stops running when every_pass ends");
    EXPECT(run(parent, scene_pair, &a) == 0 && pair_runs == 5,
           "every pass keeps the props it laid out");
}

#define STORE_ROOT_BYTES 200u

struct store_props {
    unsigned char bytes[STORE_ROOT_BYTES];
};

static int store_runs;

static void store_root(struct store_props props)
{
    (void)props;
    ++store_runs;
    CLAY(CLAY_ID("s-body"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
}
FOCAL_MEMOIZABLE(store_root, struct store_props)

struct store_scene {
    unsigned int first_id, count;
};

static void scene_store(const void *props)
{
    const struct store_scene *p = props;
    struct store_props kept;
    memset(&kept, 0x5a, sizeof kept);
    for (unsigned int i = 0; i < p->count; ++i)
        FOCAL_LAYER_MEMO(CLAY_IDI("s-root", p->first_id + i), store_root, &kept,
            .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}});
}

UTEST(layer_layout, memo_store)
{
    expect_result = utest_result;
    const struct store_scene first_three = {0, 3}, second_three = {3, 3}, none = {0, 0};
    uint16_t first, second;

    EXPECT(3u * STORE_ROOT_BYTES <= FOCAL_LAYER_MEMO_STORE_BYTES &&
           6u * STORE_ROOT_BYTES > FOCAL_LAYER_MEMO_STORE_BYTES, "store holds three roots");
    setup(256);
    first = add_layer(10, 0, 0, 100, 100);
    second = add_layer(11, 0, 0, 100, 100);
    store_runs = 0;
    EXPECT(run(first, scene_store, &first_three) == 0 && store_runs == 3, "three roots kept");
    EXPECT(layout.store_used == 3u * STORE_ROOT_BYTES / 4u, "store holds their bytes");
    EXPECT(run(first, scene_store, &first_three) == 0 && store_runs == 3, "kept roots skip");
    /* The first roots stay in the tree, so only eviction makes room. */
    EXPECT(run(second, scene_store, &second_three) == 0 && store_runs == 6,
           "roots of this pass evict the bytes of roots it does not declare: error %d",
           layout.error);
    EXPECT(layout.store_used == 3u * STORE_ROOT_BYTES / 4u, "compacted to this pass's roots");
    EXPECT(run(second, scene_store, &second_three) == 0 && store_runs == 6,
           "this pass's roots keep their bytes");
    EXPECT(run(first, scene_store, &first_three) == 0 && store_runs == 9,
           "evicted roots lay out again when declared: %d runs", store_runs);
    EXPECT(run(first, scene_store, &none) == 0, "first roots removed");
    EXPECT(run(second, scene_store, &second_three) == 0 && store_runs == 12,
           "roots evicted in turn lay out again: %d runs", store_runs);
    EXPECT(layout.store_used == 3u * STORE_ROOT_BYTES / 4u,
           "the bytes of removed roots are given back");
}

/* ---- (d) hosted layers -------------------------------------------------- */

static int host_runs;

static void scene_host(const void *props)
{
    (void)props;
    ++host_runs;
    CLAY(CLAY_ID("h-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {6, 6, 6, 255}}) {}
}

UTEST(layer_layout, host)
{
    expect_result = utest_result;
    uint16_t parent, host;

    setup(256);
    parent = add_layer(6, 0, 0, 300, 300);
    host_runs = 0;

    Focal_LayerLayout_beginFrame(&layout);
    host = Focal_LayerLayout_host(&layout, parent, 7, 1, 50, 40, scene_host, 0);
    EXPECT(host != FOCAL_LAYER_NONE, "host added: %d", layout.error);
    EXPECT(host != FOCAL_LAYER_NONE && tree.layers[host].model.parent == parent,
           "host is a child of its owner");
    EXPECT(host_runs == 1 && layout.laid_out == 1, "new host runs once");
    EXPECT(host != FOCAL_LAYER_NONE && tree.layers[host].model.width == 50 &&
           tree.layers[host].model.height == 40, "host size 50x40");
    EXPECT(host != FOCAL_LAYER_NONE && !(tree.layers[host].model.flags & FOCAL_LAYER_INLINE),
           "host is hosted, not inline");

    /* The owner positions the host; a host keeps its position. */
    Focal_Layer_setFrame(&tree, host, 7, 9, 50, 40);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(Focal_LayerLayout_host(&layout, parent, 7, 1, 50, 40, scene_host, 0) == host,
           "host found again");
    EXPECT(host_runs == 1 && layout.laid_out == 0,
           "unchanged host does not run: %d", host_runs);
    EXPECT(tree.layers[host].model.frame_x == 7 && tree.layers[host].model.frame_y == 9,
           "host keeps its position");

    Focal_LayerLayout_beginFrame(&layout);
    Focal_LayerLayout_host(&layout, parent, 7, 1, 60, 40, scene_host, 0);
    EXPECT(host_runs == 2 && tree.layers[host].model.width == 60,
           "resized host runs: %d", host_runs);
    EXPECT(tree.layers[host].model.frame_x == 7 && tree.layers[host].model.frame_y == 9,
           "resized host keeps its position");

    Focal_LayerLayout_beginFrame(&layout);
    Focal_LayerLayout_host(&layout, parent, 7, 2, 60, 40, scene_host, 0);
    EXPECT(host_runs == 3, "revision change runs the host: %d", host_runs);
    EXPECT(tree.layers[host].model.content.count == 1, "host content");
}

/* ---- (e) overflow ------------------------------------------------------ */

struct overflow_props {
    int count;
};

static void scene_overflow(const void *props)
{
    const struct overflow_props *p = props;
    int i;
    CLAY(CLAY_ID("f-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        for (i = 0; i < p->count; ++i)
            CLAY(CLAY_IDI("f", (uint32_t)i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
                .backgroundColor = {1, 1, 1, 255}}) {}
    }
}

/* scene_overflow's shape with other element ids. */
static void scene_other(const void *props)
{
    const struct overflow_props *p = props;
    int i;
    CLAY(CLAY_ID("g-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        for (i = 0; i < p->count; ++i)
            CLAY(CLAY_IDI("g", (uint32_t)i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
                .backgroundColor = {1, 1, 1, 255}}) {}
    }
}

UTEST(layer_layout, overflow)
{
    expect_result = utest_result;
    struct overflow_props small = {3}, large = {40};
    uint16_t parent;
    uint32_t used;

    setup(16);
    parent = add_layer(8, 0, 0, 100, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_overflow, &small) == 0, "small pass fits");
    EXPECT(tree.layers[parent].model.content.count == 3, "small pass content");
    used = arena.items_used;

    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(parent, scene_overflow, &large) == -1, "large pass overflows");
    EXPECT(layout.error != 0, "overflow sets the error");
    EXPECT(tree.layers[parent].model.content.count == 3, "previous content kept");
    EXPECT(arena.items_used == used, "failed pass gives back its arena space");
    EXPECT(layout.laid_out == 0, "failed pass is not counted");
}

/* Consecutive passes over different elements, each within the capacity but
 * together beyond it: each pass has the whole capacity (no ids carry over). */
UTEST(layer_layout, consecutive_passes)
{
    expect_result = utest_result;
    struct overflow_props many = {LAYOUT_ELEMENTS * 3 / 4};
    uint16_t first, second;

    setup(LAYOUT_ELEMENTS * 6);  /* every pass's items; no compaction */
    first = add_layer(8, 0, 0, 100, 100);
    second = add_layer(9, 0, 0, 100, 100);
    for (unsigned int round = 0; round < 3; ++round) {
        Focal_LayerLayout_beginFrame(&layout);
        EXPECT(run(first, scene_overflow, &many) == 0,
               "round %u first pass: %d", round, layout.error);
        EXPECT(run(second, scene_other, &many) == 0,
               "round %u second pass: %d", round, layout.error);
    }
}

static void scene_unique_clip(const void *props)
{
    unsigned int index = *(const unsigned int *)props;
    CLAY(CLAY_IDI("independent-clip", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
        .clip = {.horizontal = true}}) {}
}

/* Clay's clip cache must not accumulate IDs across Focal's independent
 * passes. The upstream cache holds 100 entries. */
UTEST(layer_layout, independent_passes_discard_clip_records)
{
    expect_result = utest_result;
    setup(1024);
    uint16_t page = add_layer(8, 0, 0, 100, 100);
    for (unsigned int index = 0; index < 150; ++index) {
        Focal_LayerLayout_beginFrame(&layout);
        ASSERT_EQ(run(page, scene_unique_clip, &index), 0);
    }
}

/* ---- (f) contracts ----------------------------------------------------- */

UTEST(layer_layout, contracts)
{
    expect_result = utest_result;
    uint32_t defaults = Clay_MinMemorySize();
    uint32_t bytes = Focal_LayerLayout_memorySize(64);
    EXPECT(bytes > 0 && bytes < defaults, "memory for 64 elements is smaller");
    EXPECT(Clay_MinMemorySize() == defaults, "limits are restored");
    EXPECT(Clay_GetCurrentContext() == 0, "no context is left current");
    EXPECT(layout.clay != 0 && Clay_GetCurrentContext() == 0,
           "init leaves the previous context current");
}

/* ---- fitting text --------------------------------------------------------- */

/* Fitting text wider than its clip, fitting text within its clip, ordinary
 * overflowing text, and fitting text whose trailing spacing crosses its clip. */
static void scene_fit(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("f-frame"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
        static const char *const texts[] = {"ABCDEFGH", "ABC", "ABCDEFGH", "ABCDE"};
        static const uint16_t fonts[] = {X70_FONT_FIT, X70_FONT_FIT, 0, X70_FONT_FIT};
        for (unsigned int i = 0; i < 4; ++i) {
            CLAY(CLAY_IDI("f-clip", i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(i == 3 ? 43 : 40), CLAY_SIZING_FIXED(10)}},
                .clip = {.horizontal = true}}) {
                Clay_String text = {.length = (int32_t)strlen(texts[i]), .chars = texts[i]};
                CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = 10, .fontId = fonts[i],
                    .letterSpacing = i == 3 ? 3 : 0,
                    .textColor = {255, 255, 255, 255}, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

/* A fitting text condenses until it fits its clip: at 2/32 its 9-pixel
 * cells advance 5 pixels, 40 in all. Others keep their font. */
UTEST(layer_layout, fit)
{
    expect_result = utest_result;
    static const unsigned int expected[] = {
        X70_FONT_CONDENSED(X70_FONT_FIT, 2), X70_FONT_FIT, 0,
        X70_FONT_CONDENSED(X70_FONT_FIT, 2)};
    unsigned int found = 0;
    uint16_t page;
    setup(64);
    page = add_layer(3, 0, 0, 200, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_fit, 0) == 0, "fit scene: %d", layout.error);
    for (uint32_t i = 0; i < tree.layers[page].model.content.count; ++i) {
        const struct Focal_DLItem *item = item_of(page, i);
        if (FOCAL_DL_OP(item) != FOCAL_DL_TEXT) continue;
        EXPECT(found < 4 && item->a == expected[found], "text %u font %u", found, item->a);
        ++found;
    }
    EXPECT(found == 4, "%u texts", found);
    EXPECT(x70_glyphs_font_size(expected[0], 10) == X70_GLYPH_SIZE(10, 9),
           "condensed glyph size %x", x70_glyphs_font_size(expected[0], 10));
}

static int allocations_live;
static void *pass_allocate(uint32_t size)
{
    void *allocation = malloc(size);
    if (allocation) ++allocations_live;
    return allocation;
}
static void pass_release(void *allocation)
{
    --allocations_live;
    free(allocation);
}
static void scene_allocated_custom(const void *props)
{
    const uint32_t size = *(const uint32_t *)props;
    void *payload;
    void *data = Focal_LayerLayout_customAllocate(77, size, &payload);
    if (payload) memset(payload, 0x5a, size);
    if (size == 65) Focal_LayerLayout_custom(77, NULL, 1);
    CLAY(CLAY_ID("allocated-custom"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
        .custom = {.customData = data}}) {}
}

UTEST(layer_layout, allocated_payload_lifetime_and_failure)
{
    expect_result = utest_result;
    setup(16);
    const uint16_t page = add_layer(3, 0, 0, 100, 100);
    uint32_t size = 64;
    Focal_LayerLayout_setAllocator(&layout, pass_allocate, pass_release);
    EXPECT(run(page, scene_allocated_custom, &size) == 0, "allocated pass succeeds");
    EXPECT(allocations_live == 0, "allocations released after conversion");
    const struct Focal_DLItem *item = item_of(page, 0);
    EXPECT(item->arg == 77 && Focal_DL_customSize(item) == size, "retained payload metadata");
    const unsigned char *payload = Focal_DL_customPayload(&arena, item);
    for (uint32_t i = 0; i < size; ++i) EXPECT(payload[i] == 0x5a, "retained copy");
    const struct Focal_DLSpan old = tree.layers[page].model.content;
    size = TEXT_BYTES + 1;
    EXPECT(run(page, scene_allocated_custom, &size) == -1, "arena overflow fails");
    EXPECT(allocations_live == 0 && tree.layers[page].model.content.first == old.first,
           "failed conversion frees temporary allocation and preserves content");
    size = 65;
    EXPECT(run(page, scene_allocated_custom, &size) == -1, "later declaration fails");
    EXPECT(allocations_live == 0, "earlier allocation freed after declaration failure");
    size = FOCAL_DL_CUSTOM_PAYLOAD + 1;
    EXPECT(run(page, scene_allocated_custom, &size) == -1, "oversize declaration fails");
    EXPECT(allocations_live == 0, "failed declaration leaks nothing");
    Focal_LayerLayout_setAllocator(&layout, 0, 0);
    size = 8;
    EXPECT(run(page, scene_allocated_custom, &size) == -1, "missing allocator fails pass");
}

static void scene_overflow_mark(const void *props)
{
    (void)props;
    /* Unclipped layer of height 100 painting a corner mark at local y = 140..151
     * (like PlaybackGridContent laying out scrolled rows past viewport height). */
    CLAY(CLAY_ID("overflow-mark"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(11), CLAY_SIZING_FIXED(11)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {80, 140}, .zIndex = 2},
        .backgroundColor = {255, 255, 255, 255}}) {}
}

UTEST(layer_layout, overflow_content_extends_damage_halo)
{
    expect_result = utest_result;
    struct FM_Rect rects[8];
    uint16_t page;
    unsigned int n;
    setup(64);
    page = add_layer(3, 0, 0, 200, 100);
    Focal_LayerLayout_beginFrame(&layout);
    EXPECT(run(page, scene_overflow_mark, 0) == 0, "overflow scene: %d", layout.error);
    EXPECT(tree.layers[page].model.halo >= 51.0f, "halo %.1f", (double)tree.layers[page].model.halo);

    /* Scroll the layer upward by -60 so local y=140..151 lands on screen y=80..91. */
    Focal_Layer_setPosition(&tree, page, 0.0f, -60.0f);
    Focal_LayerTree_drawn(&tree, 200, 100);
    Focal_Layer_setPosition(&tree, page, 0.0f, -75.0f);
    n = Focal_LayerTree_damage(&tree, 200, 100, rects, 0, 8);
    EXPECT(n > 0, "expected damage");
    int max_y1 = 0;
    for (unsigned int i = 0; i < n; ++i)
        if (rects[i].bottom > max_y1) max_y1 = rects[i].bottom;
    /* Without the overflow halo, max_y1 would stop at 100 - 60 = 40, missing y=80..91! */
    EXPECT(max_y1 >= 91, "damage bottom %d must cover scrolled mark at y=80..91", max_y1);
}

UTEST_MAIN()
