#include "assets.h"
#include "focal_components.h"
#include "focal_layout_text.h"
#include "focal_ui.h"
#include "live_slider.h"
#include "layout_probe.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utest.h"

static int *check_result;

const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    (void)omit_icon;
    return resource == 0x924 ? "\uf001SET\uf000CANCEL" : "";
}

/* Structural layout checks reserve the glyph's nominal square. */
int FM_FocalRenderer_glyphBounds(unsigned int glyph, unsigned int size,
                                int *left, unsigned int *width)
{
    (void)glyph;
    *left = 0;
    *width = size;
    return 1;
}

#define LAYERS 32u
#define ITEMS 8192u
#define TEXT_BYTES 32768u
#define ELEMENTS 256u

static struct Focal_DLItem items[ITEMS];
static char text[TEXT_BYTES];
static struct Focal_Layer layers[LAYERS];
static struct Focal_DLSpan *compact[LAYERS];
static struct Focal_DLArena arena;
static struct Focal_LayerTree tree;
static struct Focal_LayerMemo roots[LAYERS];
static struct Focal_Owner owners[LAYERS];
static struct Focal_UI *ui;
static void *ui_storage, *layout_memory;
static uint32_t slider_id;

static const struct Focal_MenuTitleStyle menu_title = {
    .background = {20, 20, 20, 255},
    .divider = {72, 72, 76, 255},
    .shadow = {.color = {0, 0, 0, 255}, .radius = 16, .offset_y = 4, .spread = 2},
};

struct layout_capture {
    Clay_ElementData control, track, marker, value, title, message;
    Clay_ElementData legend, keys[2];
    bool title_shadow, title_divider, title_white;
};
static struct layout_capture captured;
static void capture_pass(struct Focal_LayerLayout *layout, uint16_t index,
                         void *context);

static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config,
                             void *context)
{
    (void)context;
    return (Clay_Dimensions){text.length * config->fontSize / 2.0f, config->fontSize};
}

static void *test_allocate(unsigned int bytes)
{
    return malloc(bytes);
}

static void test_release(void *block)
{
    free(block);
}

static int setup(void)
{
    struct Focal_LayerLayoutHooks hooks = {
        .measure = measure, .pass_begin = Focal_layoutPassBegin,
        .pass_end = capture_pass};
    uint16_t root;
    const size_t storage_size = Focal_storageSize();
    const uint32_t layout_size = Focal_LayerLayout_memorySize(ELEMENTS);

    ui_storage = calloc(1, storage_size);
    layout_memory = calloc(1, layout_size);
    if (!ui_storage || !layout_memory) return 0;
    Focal_DLArena_init(&arena, items, ITEMS, text, TEXT_BYTES);
    Focal_LayerTree_init(&tree, layers, LAYERS, &arena, compact);
    root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    if (root == FOCAL_LAYER_NONE) return 0;
    Focal_Layer_setFrame(&tree, root, 0, 0, 720, 480);
    ui = Focal_create(ui_storage, storage_size);
    if (!ui || Focal_init(ui, &tree, owners, layout_memory, ELEMENTS,
                          roots, &hooks) != 0)
        return 0;
    Focal_setAllocator(ui, test_allocate, test_release);
    return !Focal_error(ui);
}

static uint32_t rgba(Clay_Color color)
{
    return (uint32_t)color.r | (uint32_t)color.g << 8 |
        (uint32_t)color.b << 16 | (uint32_t)color.a << 24;
}

static void capture_pass(struct Focal_LayerLayout *layout, uint16_t index,
                         void *context)
{
    (void)context;
    if (index != 0) return;
    const struct Focal_Theme *theme = Focalized_theme();
    const struct Focal_SliderStyle *style = &theme->slider;
    captured = (struct layout_capture){0};
    Clay_Context *previous = Clay_GetCurrentContext();
    Clay_SetCurrentContext(layout->clay);
    captured.control = Clay_GetElementData((Clay_ElementId){.id = slider_id});
    const float top = theme->title_height + style->track_top;
    captured.track = layout_box_at(style->track_width / 2.0f, top + 1,
        style->track_width, style->track_length);
    if (!captured.track.found)
        captured.track = layout_box_at(style->track_width / 2.0f,
            top + style->track_length - 1, style->track_width, style->track_length);
    Clay_SetCurrentContext(previous);
    unsigned int keys = 0;
    for (uint16_t layer = 0; layer < tree.count; ++layer) {
        struct Focal_LayerMap map;
        Focal_Layer_contentMap(&tree, layer, &map);
        const struct Focal_DLSpan *span = &tree.layers[layer].model.content;
        for (unsigned int i = 0; i < span->count; ++i) {
            const struct Focal_DLItem *item = &items[span->first + i];
            if (FOCAL_DL_OP(item) == FOCAL_DL_SHADOW && item->rgba == rgba(menu_title.shadow.color))
                captured.title_shadow = true;
            const Clay_ElementData data = {.found = true, .boundingBox = {
                map.x + item->x * map.scale_x / FOCAL_DL_SUBPIXEL,
                map.y + item->y * map.scale_y / FOCAL_DL_SUBPIXEL,
                item->w * map.scale_x / FOCAL_DL_SUBPIXEL,
                item->h * map.scale_y / FOCAL_DL_SUBPIXEL}};
            if (data.boundingBox.y < theme->title_height) {
                if (FOCAL_DL_OP(item) == FOCAL_DL_BORDER && data.boundingBox.width == 720 &&
                    data.boundingBox.height == theme->title_height &&
                    item->rgba == rgba(menu_title.divider))
                    captured.title_divider = true;
                if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT && item->rgba == 0xffffffffu)
                    captured.title_white = true;
            }
            /* The only text drawn across the middle column of the page. */
            if (FOCAL_DL_OP(item) == FOCAL_DL_TEXT && item->rgba == rgba(style->line) &&
                data.boundingBox.y > 200 && data.boundingBox.y < 280 &&
                data.boundingBox.x < 360 && data.boundingBox.x + data.boundingBox.width > 360)
                captured.message = data;
            if (FOCAL_DL_OP(item) == FOCAL_DL_RECT) {
                if (item->rgba == rgba(style->knob) &&
                    data.boundingBox.height == style->knob_height) captured.marker = data;
                if (item->rgba == rgba(style->value_background) &&
                    data.boundingBox.height == style->value_height) captured.value = data;
                if (item->rgba == rgba((Clay_Color){0, 0, 0, 153}) &&
                    data.boundingBox.height == theme->title_height) captured.title = data;
                if (item->rgba == rgba(theme->key_action.background) &&
                    data.boundingBox.height == theme->key_action.height)
                    captured.legend = data;
                if (keys < 2 && item->rgba == rgba(theme->key_action.key_background) &&
                    data.boundingBox.height == theme->key_action.cap_height)
                    captured.keys[keys++] = data;
            }
        }
    }
}

static void live_slider(const void *props)
{
    struct Focal_Theme theme = *Focalized_theme();
    theme.menu_title = &menu_title;
    FOCAL_THEME(&theme) {
        struct Focal_LiveSliderProps slider = *(const struct Focal_LiveSliderProps *)props;
        slider.id = slider_id = FOCAL_ID("test-slider").id;
        Focal_LiveSlider(slider);
    }
}

static void ignore_request(void *context, unsigned int operation, int target)
{
    (void)context;
    (void)operation;
    (void)target;
}

UTEST(live_slider_layout, badge_between_title_and_legend)
{
    check_result = utest_result;
    ASSERT_TRUE(setup());
    struct Focal_SliderContent content = {.title = {"LCD BRIGHTNESS"}, .value = {"-5"}, .live_image = 1,
        .hints = {{FOCAL_FOOTER_GLYPH_CONFIRM, 0x924}, {FOCAL_FOOTER_GLYPH_CANCEL, 0x924}}};
    const char *titles[] = {"LCD BRIGHTNESS", "LCD COLOR"};
    uint32_t revision = 0;
    double now = 0;
    /* Both controllers share the badge geometry at every published level. */
    for (unsigned int slider = 0; slider < 2; ++slider) {
        strcpy(content.title.utf8, titles[slider]);
        for (int level = 0; level <= 10; ++level) {
            content.minimum = 0;
            content.maximum = 10;
            content.current = level;
            snprintf(content.value.utf8, sizeof content.value.utf8,
                level > 5 ? "+%d" : "%d", level - 5);
            const struct Focal_LiveSliderProps props = {
                .content = &content, .request = ignore_request};
            (void)Focal_frame(ui, live_slider, &props, ++revision, now);
            now += 16;
            const struct layout_capture *layout = &captured;
            ASSERT_TRUE(layout->control.found && layout->track.found &&
                        layout->value.found && layout->title.found &&
                        layout->marker.found);
            ASSERT_TRUE(layout->title.boundingBox.x == 0 && layout->title.boundingBox.y == 0);
            ASSERT_TRUE(layout->title.boundingBox.width == 720 &&
                        layout->title.boundingBox.height == 48);
            ASSERT_FALSE(layout->title_shadow);
            ASSERT_TRUE(layout->title_divider && layout->title_white);
            /* One plate behind the row, with the key caps on it. */
            const Clay_BoundingBox legend = layout->legend.boundingBox;
            float legend_top = legend.y;
            ASSERT_TRUE(layout->legend.found && legend.height == 36);
            for (unsigned int key = 0; key < 2; ++key) {
                const Clay_BoundingBox cap = layout->keys[key].boundingBox;
                ASSERT_TRUE(layout->keys[key].found && cap.height == 22);
                ASSERT_TRUE(cap.y == legend.y + 7 && cap.x > legend.x &&
                            cap.x + cap.width < legend.x + legend.width);
            }
            /* BACK's cap is as wide as its word. */
            ASSERT_TRUE(layout->keys[1].boundingBox.width > layout->keys[0].boundingBox.width);
            ASSERT_TRUE(layout->value.boundingBox.height == 72);
            ASSERT_TRUE(layout->value.boundingBox.y >=
                        layout->title.boundingBox.y + layout->title.boundingBox.height);
            ASSERT_TRUE(layout->value.boundingBox.y + layout->value.boundingBox.height <=
                        legend_top);
            float expected = layout->marker.boundingBox.y + layout->marker.boundingBox.height / 2 -
                layout->value.boundingBox.height / 2;
            float minimum = layout->title.boundingBox.y + layout->title.boundingBox.height;
            float maximum = legend_top - layout->value.boundingBox.height;
            if (expected < minimum) expected = minimum;
            if (expected > maximum) expected = maximum;
            ASSERT_TRUE(fabsf(layout->value.boundingBox.y - expected) < .1f);
        }
    }
    /* A message (CHECK THE FINDER) clears the value's box and leaves the controller where it was. */
    const struct layout_capture plain = captured;
    ASSERT_FALSE(plain.message.found);
    strcpy(content.message.utf8, "CHECK THE FINDER");
    const struct Focal_LiveSliderProps props = {.content = &content, .request = ignore_request};
    (void)Focal_frame(ui, live_slider, &props, ++revision, now);
    ASSERT_TRUE(captured.message.found);
    ASSERT_TRUE(captured.message.boundingBox.x >
                    captured.value.boundingBox.x + captured.value.boundingBox.width &&
                captured.message.boundingBox.x + captured.message.boundingBox.width < 720);
    ASSERT_TRUE(captured.value.boundingBox.y == plain.value.boundingBox.y &&
                captured.marker.boundingBox.y == plain.marker.boundingBox.y);
    ASSERT_TRUE(!Focal_error(ui) && !Focal_layoutError(ui));
    Focal_reset(ui);
    free(ui_storage);
    free(layout_memory);
}

UTEST_MAIN()
