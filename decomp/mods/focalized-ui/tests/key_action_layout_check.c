#include "assets.h"
#include "layout_probe.h"
#include "focal_components.h"
#include "focal_ui.h"
#include <assert.h>
#include <string.h>

#include "utest.h"

static int *check_result;

/* The Q legend's stock caption: the rotary dial glyph F22F, then SET. */
const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    (void)omit_icon;
    if (resource == 0x9df) return "SET";
    if (resource == 0x924) return "SETCANCEL";
    return "";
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

static unsigned char memory[2u * 1024u * 1024u];

/* Three UTF-8 bytes per label, half the font size per byte. */
static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config,
                               void *context)
{
    (void)context;
    return (Clay_Dimensions){text.length * config->fontSize / 2.0f, config->fontSize};
}

struct key_action_probe {
    const struct Focal_Theme *theme;
    const struct Focal_FooterHint *hints;
    uint32_t *legend_id;
    enum Focal_KeyActionPlacement placement;
};

static void draw_keys(const void *props)
{
    const struct key_action_probe *probe = props;
    FOCAL_THEME(probe->theme) {
        CLAY(CLAY_ID("focalized-ui-q"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)}},
        }) {
            *probe->legend_id = FOCAL_ID("test-key-actions").id;
            FOCAL_KEY_ACTION_ROW(
                .id = *probe->legend_id,
                .hints = probe->hints, .count = 2, .placement = probe->placement,
                .anchor = CLAY_ID("focalized-ui-q").id,
            );
        }
    }
}

UTEST(key_action_layout, caps_fit_their_words)
{
    check_result = utest_result;
    Clay_SetMaxElementCount(256);
    Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(sizeof memory, memory),
        (Clay_Dimensions){720, 480}, (Clay_ErrorHandler){0});
    Clay_SetMeasureTextFunction(measure, 0);
    const struct Focal_FooterHint hints[] = {
        {FOCAL_FOOTER_GLYPH_INLINE, 0x9df}, {FOCAL_FOOTER_GLYPH_CONFIRM, 0x924}};
    const struct Focal_Theme *theme = Focalized_theme();

    uint32_t legend_id = 0;
    const struct key_action_probe probe = {theme, hints, &legend_id, FOCAL_KEY_ACTION_PANEL};
    Clay_RenderCommandArray commands = layout_probe_draw(draw_keys, &probe);
    Clay_ElementData legend = Clay_GetElementData((Clay_ElementId){.id = legend_id});
    const struct Focal_KeyActionStyle *style = &theme->key_action;
    Clay_BoundingBox caps[2] = {0};
    unsigned int count = 0;
    for (int32_t i = 0; i < commands.length; ++i) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_RECTANGLE &&
            command->boundingBox.height == style->cap_height &&
            !memcmp(&command->renderData.rectangle.backgroundColor, &style->key_background, sizeof(Clay_Color))) {
            ASSERT_LT(count, 2u);
            caps[count++] = command->boundingBox;
        }
        /* A sheet is the row's plate: no hint has its own. */
        ASSERT_FALSE(command->commandType == CLAY_RENDER_COMMAND_TYPE_RECTANGLE &&
                     command->boundingBox.height == style->height);
    }
    ASSERT_TRUE(legend.found && count == 2);
    /* A cap is as wide as its word (three bytes of the dial's glyph, then OK) and its padding;
     * Clay takes the tracking after the last letter off. */
    ASSERT_EQ(3 * style->cap_size / 2.0f + 2 * style->cap_padding - 1, caps[0].width);
    ASSERT_EQ(2 * style->cap_size / 2.0f + 2 * style->cap_padding - 1, caps[1].width);
    ASSERT_TRUE(caps[1].x + caps[1].width <= legend.boundingBox.x + legend.boundingBox.width);
}

/* The plates over the picture, for a row with words or without. */
static unsigned int plates(const struct Focal_FooterHint *hints)
{
    const struct Focal_Theme *theme = Focalized_theme();
    uint32_t legend_id = 0;
    const struct key_action_probe probe = {theme, hints, &legend_id, FOCAL_KEY_ACTION_BAR};
    Clay_RenderCommandArray commands = layout_probe_draw(draw_keys, &probe);
    unsigned int count = 0;
    for (int32_t i = 0; i < commands.length; ++i)
        count += commands.internalArray[i].commandType == CLAY_RENDER_COMMAND_TYPE_RECTANGLE &&
                 commands.internalArray[i].boundingBox.height == theme->key_action.height;
    return count;
}

UTEST(key_action_layout, no_plate_without_hints)
{
    check_result = utest_result;
    Clay_SetMaxElementCount(256);
    Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(sizeof memory, memory),
        (Clay_Dimensions){720, 480}, (Clay_ErrorHandler){0});
    Clay_SetMeasureTextFunction(measure, 0);
    const struct Focal_FooterHint hints[] = {
        {FOCAL_FOOTER_GLYPH_INLINE, 0x9df}, {FOCAL_FOOTER_GLYPH_CONFIRM, 0x924}};
    /* The resource 0x111 has no caption on this body. */
    const struct Focal_FooterHint silent[] = {
        {FOCAL_FOOTER_GLYPH_INLINE, 0x111}, {FOCAL_FOOTER_GLYPH_INLINE, 0x111}};
    ASSERT_EQ(1u, plates(hints));
    ASSERT_EQ(0u, plates(silent));
}

UTEST_MAIN()
