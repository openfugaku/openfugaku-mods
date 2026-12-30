#include "assets.h"
#include "layout_probe.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "x70_icons.h"
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "utest.h"

/* Stock captions are outside these title and rail layouts. */
const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource;
    (void)omit_icon;
    return "";
}

static int *check_result;

static unsigned char memory[4u * 1024u * 1024u];
static float text_width_scale = 1;
static int text_is_estimated, measurement_estimates;
int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size, int *left, unsigned int *width)
{ *left = 0; *width = size; return 1; }
unsigned int x70_utf8_encode(char *out, unsigned int code) { out[0] = '?'; return 1; }
static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config, void *context)
{
    if (text_is_estimated) ++measurement_estimates;
    return (Clay_Dimensions){text.length * config->fontSize / 2.0f * text_width_scale, config->fontSize};
}
static int estimated(void *context) { (void)context; return measurement_estimates; }
static void box(Clay_ElementId id, float x, float y, float w, float h)
{
    int *utest_result = check_result;
    Clay_ElementData data = Clay_GetElementData(id);
    ASSERT_TRUE(data.found);
    ASSERT_TRUE(fabsf(data.boundingBox.x - x) < .1f);
    ASSERT_TRUE(fabsf(data.boundingBox.y - y) < .1f);
    ASSERT_TRUE(fabsf(data.boundingBox.width - w) < .1f);
    ASSERT_TRUE(fabsf(data.boundingBox.height - h) < .1f);
}
struct tab_probe {
    const struct Focal_Theme *theme;
    struct Focal_TabRailProps *rail;
    const struct Focal_TitleBarProps *title;
};

static void draw_tabs(const void *props)
{
    const struct tab_probe *probe = props;
    CLAY(CLAY_ID("root"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {
        CLAY(CLAY_ID("rail"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(probe->theme->list_left), CLAY_SIZING_GROW(0)}},
        }) {
            FOCAL_THEME(probe->theme) {
                probe->rail->id = FOCAL_ID("test-tabs").id;
                Focal_TabRail(*probe->rail);
            }
        }
        CLAY(CLAY_ID("list-column"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_THEME(probe->theme) {
                Focal_TitleBar(*probe->title);
            }
            CLAY(CLAY_ID("list-edge"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            }) {}
        }
    }
}

static void check(unsigned int selected, int focused, unsigned int count, unsigned int percent)
{
    int *utest_result = check_result;
    struct Focal_Theme theme;
    ASSERT_TRUE(!Focal_Theme_scale(Focalized_theme(), percent, &theme));
    float scale = percent / 100.0f;
    struct Focal_TabRailProps rail = {.tab_count = count, .tab = selected,
        .focus_scope = focused ? FOCAL_FOCUS_SCOPE_TABS : FOCAL_FOCUS_SCOPE_ROWS};
    for (unsigned int i = 0; i < count; ++i)
        rail.tabs[i] = i < count - 3 ?
            (count == 6 ? FOCAL_ASSET_TAB_PLAYBACK_1 : FOCAL_ASSET_TAB_CAMERA_1) + i :
            FOCAL_ASSET_TAB_SETUP_1 + i - (count - 3);
    struct Focal_TitleBarProps title = {
        .accent = selected >= count - 3 ? FOCAL_ACCENT_BLUE :
            count == 6 ? FOCAL_ACCENT_GREEN : FOCAL_ACCENT_RED};
    title.badge_glyph = title.accent == FOCAL_ACCENT_RED ? 0xf02fu : 0;
    strcpy(title.title.utf8, "MENU");
    Clay_SetMaxElementCount(512);
    Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(sizeof memory, memory),
        (Clay_Dimensions){720 * scale, 480 * scale}, (Clay_ErrorHandler){0});
    Clay_SetMeasureTextFunction(measure, 0);
    const struct tab_probe probe = {&theme, &rail, &title};
    Clay_RenderCommandArray commands = layout_probe_draw(draw_tabs, &probe);
    box(CLAY_ID("list-edge"), theme.list_left, theme.title_height,
        720 * scale - theme.list_left, 480 * scale - theme.title_height);
    for (unsigned int i = 0; i < count; ++i)
        box((Clay_ElementId){.id = Focal_TabRail_member(rail.id, i)}, 0,
            i * theme.tab_height, theme.list_left, theme.tab_height);
    const unsigned int badge_image = title.accent == FOCAL_ACCENT_GREEN ? X70_ICON_PLAYBACK :
        title.accent == FOCAL_ACCENT_BLUE ? X70_ICON_WRENCH : 0;
    const float badge_x = theme.list_left + theme.content_padding_left;
    const float badge_y = (theme.title_height - theme.badge_height) / 2.0f;
    const float image_x = badge_x + (theme.badge_width - theme.badge_playback_size) / 2.0f;
    const float image_y = badge_y + (theme.badge_height - theme.badge_playback_size) / 2.0f;
    int rail_fill = 0, selected_box = 0, title_band = 0, badge = 0, image = 0;
    unsigned int strips = 0;
    for (int i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_IMAGE) {
            if (badge_image &&
                (unsigned int)(uintptr_t)command->renderData.image.imageData == badge_image &&
                fabsf(command->boundingBox.x - image_x) < .1f &&
                fabsf(command->boundingBox.y - image_y) < .1f &&
                fabsf(command->boundingBox.width - theme.badge_playback_size) < .1f)
                image = 1;
            continue;
        }
        if (command->commandType != CLAY_RENDER_COMMAND_TYPE_RECTANGLE) continue;
        const Clay_BoundingBox b = command->boundingBox;
        const Clay_Color color = command->renderData.rectangle.backgroundColor;
        const Clay_Color fill = focused ? theme.rail_focused : theme.rail;
        if (!memcmp(&color, &fill, sizeof color) && b.x == 0 && b.y == 0 &&
            b.width == theme.rail_width && b.height == 480 * scale) rail_fill = 1;
        if (b.x == theme.rail_width && b.width == theme.tab_separator_width &&
            b.height == theme.tab_height) ++strips;
        if (b.x == 0 && b.width == theme.tab_box_width &&
            b.y == selected * theme.tab_height - (selected ? theme.tab_box_overhang : 0) &&
            b.height == theme.tab_height + theme.tab_box_overhang * (selected ? 2 : 1)) {
            Clay_Color expected = focused ? Focal_Theme_accent(&theme, title.accent) : theme.tab_selected;
            ASSERT_TRUE(!memcmp(&color, &expected, sizeof color));
            selected_box = 1;
        }
        if (b.x == theme.list_left + theme.content_padding_left &&
            b.y == (theme.title_height - theme.badge_height) / 2.0f &&
            b.width == theme.badge_width && b.height == theme.badge_height) badge = 1;
        if (!memcmp(&color, &theme.title_background, sizeof color)) {
            ASSERT_TRUE(b.x == theme.list_left && b.width == 720 * scale - theme.list_left);
            title_band = 1;
        }
    }
    ASSERT_TRUE(rail_fill && selected_box && title_band && badge);
    ASSERT_TRUE(image == !!badge_image);
    ASSERT_TRUE(strips == (focused ? count : 0u));
    /* No tab pointers; the rail emits only owned section vectors and digits. */
    for (int i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_IMAGE)
            ASSERT_TRUE((uintptr_t)command->renderData.image.imageData != 0xfe5f792au);
    }
}
UTEST(tab_bar, rail_selection_and_list_edges)
{
    check_result = utest_result;
    for (unsigned int p = 100; p <= 200; p += 100)
        for (unsigned int n = 6; n <= 8; n += 2)
            for (unsigned int tab = 0; tab < n; ++tab)
                for (int focus = 0; focus < 2; ++focus) check(tab, focus, n, p);
}

static void *tab_allocate(unsigned int bytes) { return malloc(bytes); }
static void tab_release(void *block) { free(block); }

UTEST(tab_bar, retained_artwork_tracks_theme_metrics_and_selection)
{
    static struct Focal_DLItem items[2048];
    static char text[4096];
    static struct Focal_Layer layers[64];
    static struct Focal_DLSpan *compact[64];
    static struct Focal_LayerMemo roots[64];
    static struct Focal_Owner owners[64];
    struct Focal_DLArena arena;
    struct Focal_LayerTree tree;
    struct Focal_Theme theme = *Focalized_theme();
    struct Focal_TabRailProps rail = {.tab_count = 3, .tab = 0,
        .tabs = {FOCAL_ASSET_TAB_CAMERA_1, FOCAL_ASSET_TAB_CAMERA_2, FOCAL_ASSET_TAB_SETUP_1}};
    struct Focal_TitleBarProps title = {0};
    const struct tab_probe probe = {&theme, &rail, &title};
    const struct Focal_LayerLayoutHooks hooks = {.measure = measure, .estimated = estimated};
    void *storage = calloc(1, Focal_storageSize());
    void *clay = malloc(Focal_LayerLayout_memorySize(512));
    struct Focal_UI *ui = Focal_create(storage, Focal_storageSize());
    ASSERT_TRUE(ui && clay);
    Focal_DLArena_init(&arena, items, 2048, text, sizeof text);
    Focal_LayerTree_init(&tree, layers, 64, &arena, compact);
    uint16_t root = Focal_Layer_add(&tree, FOCAL_LAYER_NONE, 1, 0);
    Focal_Layer_setFrame(&tree, root, 0, 0, 720, 480);
    ASSERT_EQ(0, Focal_init(ui, &tree, owners, clay, 512, roots, &hooks));
    Focal_setAllocator(ui, tab_allocate, tab_release);
    (void)Focal_frame(ui, draw_tabs, &probe, 1, 0);
    ASSERT_FALSE(Focal_error(ui));
    uint16_t tab = FOCAL_LAYER_NONE;
    for (uint16_t i = 0; i < tree.count; ++i)
        if (layers[i].model.width == theme.rail_width && layers[i].model.frame_y == 2 * theme.tab_height)
            tab = i;
    ASSERT_NE(FOCAL_LAYER_NONE, tab);
    uint32_t revision = layers[tab].model.content_revision;
    (void)Focal_frame(ui, draw_tabs, &probe, 2, 16);
    ASSERT_FALSE(Focal_error(ui));
    ASSERT_EQ(revision, layers[tab].model.content_revision);
    /* In-place theme changes must not rely on the theme pointer changing. */
    theme.tab_ink.r += 10;
    (void)Focal_frame(ui, draw_tabs, &probe, 3, 32);
    ASSERT_FALSE(Focal_error(ui));
    ASSERT_NE(revision, layers[tab].model.content_revision);
    revision = layers[tab].model.content_revision;
    text_width_scale = 2;
    Focal_invalidate(ui);
    (void)Focal_frame(ui, draw_tabs, &probe, 4, 48);
    ASSERT_FALSE(Focal_error(ui));
    ASSERT_NE(revision, layers[tab].model.content_revision);
    rail.tab = 2;
    (void)Focal_frame(ui, draw_tabs, &probe, 5, 64);
    ASSERT_FALSE(Focal_error(ui));
    ASSERT_EQ((float)theme.tab_box_width, layers[tab].model.width);
    text_width_scale = 3;
    text_is_estimated = 1;
    Focal_invalidate(ui);
    (void)Focal_frame(ui, draw_tabs, &probe, 6, 80);
    ASSERT_FALSE(Focal_error(ui));
    revision = layers[tab].model.content_revision;
    text_width_scale = 2;
    text_is_estimated = measurement_estimates = 0;
    Focal_invalidate(ui);
    (void)Focal_frame(ui, draw_tabs, &probe, 7, 96);
    ASSERT_FALSE(Focal_error(ui));
    ASSERT_NE(revision, layers[tab].model.content_revision);
    revision = layers[tab].model.content_revision;
    theme.tab_selected.r = theme.tab_selected.r > 100 ? 0 : 200;
    const uint32_t capacity = arena.item_capacity;
    arena.item_capacity = 0;
    Focal_invalidate(ui);
    (void)Focal_frame(ui, draw_tabs, &probe, 8, 112);
    ASSERT_TRUE(Focal_error(ui));
    ASSERT_EQ(revision, layers[tab].model.content_revision);
    arena.item_capacity = capacity;
    /* Retry the same revision: the failed pass did not publish its key. */
    (void)Focal_frame(ui, draw_tabs, &probe, 8, 128);
    ASSERT_NE(revision, layers[tab].model.content_revision);
    text_width_scale = 1;
    Focal_reset(ui);
    free(clay);
    free(storage);
}

UTEST_MAIN()
