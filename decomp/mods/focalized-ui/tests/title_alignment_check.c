#include "assets.h"
#include "layout_probe.h"
#include "focal_components.h"
#include "focal_ui.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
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

static void fail_check(void)
{
    int *utest_result = check_result;
    ASSERT_TRUE(0);
}

static unsigned char clay_memory[2u * 1024u * 1024u];

int FM_FocalRenderer_glyphBounds(unsigned int glyph, unsigned int size,
                                int *left, unsigned int *width)
{
    (void)glyph;
    *left = 0;
    *width = size;
    return 1;
}

/* A custom setting icon's GVFF cell: 40 by 30 units. */
int x70_vectors_measure(unsigned int id, unsigned int height,
                        unsigned int *width)
{
    if (id != 0xff00abcdu || !height) return -1;
    *width = (40u * height + 15u) / 30u;
    return 0;
}

unsigned int x70_utf8_encode(char *out, unsigned int code)
{
    (void)code;
    out[0] = '?';
    return 1;
}

static Clay_Dimensions measure_text(Clay_StringSlice text,
                                    Clay_TextElementConfig *config,
                                    void *context)
{
    (void)context;
    return (Clay_Dimensions){
        .width = (float)text.length *
            ((float)config->fontSize / 2.0f + (float)config->letterSpacing),
        .height = (float)config->fontSize,
    };
}

static const Clay_RenderCommand *text_command(Clay_RenderCommandArray commands,
                                             const char *text)
{
    int *utest_result = check_result;
    size_t length = strlen(text);
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        Clay_StringSlice content;
        if (command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT) continue;
        content = command->renderData.text.stringContents;
        if ((size_t)content.length == length &&
            command->renderData.text.textColor.a &&
            memcmp(content.chars, text, length) == 0)
            return command;
    }
    fail_check();
    return 0;
}

static int find_centered_horizontal_clip(Clay_RenderCommandArray commands,
                                         float center, float minimum_width,
                                         Clay_BoundingBox *bounds)
{
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType != CLAY_RENDER_COMMAND_TYPE_SCISSOR_START) continue;
        if (fabsf(command->boundingBox.x + command->boundingBox.width / 2.0f - center) < 0.1f &&
            fabsf(command->boundingBox.y) < 0.1f &&
            command->boundingBox.width >= minimum_width &&
            fabsf(command->boundingBox.height - 48.0f) < 0.1f) {
            *bounds = command->boundingBox;
            return i;
        }
    }
    return -1;
}

static void begin_layout(int width)
{
    Clay_SetMaxElementCount(256);
    Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(
        sizeof clay_memory, clay_memory), (Clay_Dimensions){(float)width, 480},
        (Clay_ErrorHandler){0});
    Clay_SetMeasureTextFunction(measure_text, 0);
}

struct title_probe {
    const struct Focal_Theme *theme;
    const struct Focal_TitleBarProps *bar;
    const struct Focal_Row *page;
};

static void draw_title(const void *props)
{
    const struct title_probe *probe = props;
    FOCAL_THEME(probe->theme) {
        if (probe->bar) Focal_TitleBar(*probe->bar);
        else FOCAL_FULL_PAGE_TITLE(.title = probe->page,
                                   .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
    }
}

static Clay_RenderCommandArray root_title(
    struct Focal_TitleBarProps *props, const struct Focal_Theme *theme)
{
    begin_layout(630);
    return layout_probe_draw(draw_title, &(const struct title_probe){.theme = theme, .bar = props});
}

static Clay_RenderCommandArray pushed_title(
    struct Focal_Row *title, const struct Focal_Theme *theme)
{
    begin_layout(720);
    return layout_probe_draw(draw_title, &(const struct title_probe){.theme = theme, .page = title});
}

static int find_horizontal_clip(Clay_RenderCommandArray commands,
                               float left, float minimum_width,
                               Clay_BoundingBox *bounds)
{
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType != CLAY_RENDER_COMMAND_TYPE_SCISSOR_START) continue;
        if (fabsf(command->boundingBox.x - left) < 0.1f &&
            fabsf(command->boundingBox.y) < 0.1f &&
            command->boundingBox.width >= minimum_width &&
            fabsf(command->boundingBox.height - 48.0f) < 0.1f) {
            *bounds = command->boundingBox;
            return i;
        }
    }
    return -1;
}

static void set_title(struct Focal_Text *text, const char *value)
{
    int *utest_result = check_result;
    size_t length = strlen(value);
    ASSERT_TRUE(length < sizeof text->utf8);
    memcpy(text->utf8, value, length + 1u);
}

UTEST(title_alignment, centered_and_left_title_bars)
{
    check_result = utest_result;
    struct Focal_Theme theme = *Focalized_theme();
    /* The shooting menu's title: its red accent has no category badge. */
    struct Focal_TitleBarProps title_props = {.pages = 4, .accent = FOCAL_ACCENT_RED};
    Clay_RenderCommandArray commands;
    Clay_BoundingBox title_clip;
    int clip_index;
    const Clay_RenderCommand *text, *counter;

    ASSERT_TRUE(Focal_Theme_x100vi.title_alignment == FOCAL_TITLE_ALIGN_LEFT);
    set_title(&title_props.title, "MENU");
    commands = root_title(&title_props, &theme);
    text = text_command(commands, "MENU");
    ASSERT_TRUE(fabsf(text->boundingBox.x -
                 (float)theme.content_padding_left) < 0.1f);

    theme.title_alignment = FOCAL_TITLE_ALIGN_CENTER;
    commands = root_title(&title_props, &theme);
    clip_index = find_centered_horizontal_clip(commands, 315.0f, 200.0f,
                                                &title_clip);
    ASSERT_TRUE(clip_index >= 0);
    text = text_command(commands, "MENU");
    counter = text_command(commands, "/4");
    ASSERT_TRUE(fabsf((text->boundingBox.x + text->boundingBox.width / 2.0f) -
                 315.0f) < 0.1f);
    ASSERT_TRUE(counter->boundingBox.x >=
           title_clip.x + title_clip.width - 0.1f);
    ASSERT_TRUE(fabsf(counter->boundingBox.x + counter->boundingBox.width -
                 (630.0f - (float)theme.title_padding_right)) < 0.1f);

    memset(title_props.title.utf8, 'W', sizeof title_props.title.utf8 - 1u);
    title_props.title.utf8[sizeof title_props.title.utf8 - 1u] = '\0';
    commands = root_title(&title_props, &theme);
clip_index = find_centered_horizontal_clip(commands, 315.0f, 200.0f,
                                                &title_clip);
    ASSERT_TRUE(clip_index >= 0);
    text = text_command(commands, title_props.title.utf8);
    counter = text_command(commands, "/4");
    ASSERT_TRUE(text->boundingBox.width > title_clip.width);
    ASSERT_TRUE(counter->boundingBox.x >= title_clip.x + title_clip.width - 0.1f);
    ASSERT_TRUE(clip_index < (int)(text - commands.internalArray));

    struct Focal_Row pushed = {.icon_glyph = 0xf011};
    set_title(&pushed.label, "PUSHED PAGE");
    commands = pushed_title(&pushed, &theme);
    clip_index = find_horizontal_clip(commands,
        (float)(theme.title_back_size + 2u * theme.popup_window_back_gap),
        500.0f, &title_clip);
    ASSERT_TRUE(clip_index >= 0);
    text = text_command(commands, "PUSHED PAGE");
    const Clay_RenderCommand *icon = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT &&
            command->renderData.text.fontSize == theme.text_size &&
            command->renderData.text.stringContents.length == 1 &&
            command->renderData.text.stringContents.chars[0] == '?') {
            icon = command;
            break;
        }
    }
    ASSERT_TRUE(icon);
    ASSERT_TRUE(fabsf((icon->boundingBox.x +
                  text->boundingBox.x + text->boundingBox.width) / 2.0f -
                 360.0f) < 0.1f);

    memset(pushed.label.utf8, 'W', sizeof pushed.label.utf8 - 1u);
    pushed.label.utf8[sizeof pushed.label.utf8 - 1u] = '\0';
    commands = pushed_title(&pushed, &theme);
    clip_index = find_horizontal_clip(commands,
        (float)(theme.title_back_size + 2u * theme.popup_window_back_gap),
        500.0f, &title_clip);
    ASSERT_TRUE(clip_index >= 0);
    text = text_command(commands, pushed.label.utf8);
    ASSERT_TRUE(text->boundingBox.width > title_clip.width);
    ASSERT_TRUE(clip_index < (int)(text - commands.internalArray));
}

UTEST(title_alignment, custom_vector_title_icon_keeps_its_aspect)
{
    check_result = utest_result;
    struct Focal_Theme theme = *Focalized_theme();
    struct Focal_Row pushed = {.icon_vector = 0xff00abcdu};
    set_title(&pushed.label, "PUSHED PAGE");
    Clay_RenderCommandArray commands = pushed_title(&pushed, &theme);
    const Clay_RenderCommand *icon = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_IMAGE &&
            (uintptr_t)command->renderData.image.imageData == 0xff00abcdu) {
            icon = command;
            break;
        }
    }
    ASSERT_TRUE(icon);
    ASSERT_TRUE(fabsf(icon->boundingBox.height -
                 (float)theme.icon_vector_height) < 0.1f);
    ASSERT_TRUE(fabsf(icon->boundingBox.width - 40.0f) < 0.1f);
}

/* The leading picture of a list row (lib/focal/components/ListItem.c). */
void Focal__listIcon(const struct Focal_Row *row, unsigned int role, unsigned char accent);

static void draw_row_icon(const void *props)
{
    FOCAL_THEME(Focalized_theme()) {
        CLAY(CLAY_ID("icon-row"), {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}}}) {
            Focal__listIcon(props, FOCAL_ASSET_NONE, 0);
            CLAY(CLAY_ID("after-icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(1)}},
                .backgroundColor = {1, 2, 3, 255},
            }) {}
        }
    }
}

static int row_icon_boxes(const struct Focal_Row *row, Clay_BoundingBox *icon, float *after)
{
    int found = 0;
    begin_layout(720);
    Clay_RenderCommandArray commands = layout_probe_draw(draw_row_icon, row);
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_IMAGE) {
            *icon = command->boundingBox;
            found |= 1;
        } else if (command->commandType == CLAY_RENDER_COMMAND_TYPE_RECTANGLE &&
                   command->renderData.rectangle.backgroundColor.b == 3.0f) {
            *after = command->boundingBox.x;
            found |= 2;
        }
    }
    return found == 3;
}

/* CONTROL RING SETTING: a mod's picture as small as stock's sits centered in
 * the cell, and the label after it stays where a full-size one has it. */
UTEST(title_alignment, a_smaller_row_icon_keeps_its_cell)
{
    struct Focal_Row row = {.icon_vector = 0xff00abcdu};
    Clay_BoundingBox full, small;
    float full_after, small_after;
    ASSERT_TRUE(row_icon_boxes(&row, &full, &full_after));
    row.icon_vector_height = 25;
    ASSERT_TRUE(row_icon_boxes(&row, &small, &small_after));
    EXPECT_NEAR(30.0f, full.height, 0.1f);
    EXPECT_NEAR(25.0f, small.height, 0.1f);
    EXPECT_NEAR(33.0f, small.width, 0.1f);
    EXPECT_NEAR(full_after, small_after, 0.1f);
    EXPECT_NEAR(full.x + full.width / 2.0f, small.x + small.width / 2.0f, 1.0f);
    EXPECT_NEAR(full.y + full.height / 2.0f, small.y + small.height / 2.0f, 1.0f);
}

UTEST_MAIN()
