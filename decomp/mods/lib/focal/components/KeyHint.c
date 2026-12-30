#include "KeyHint.h"
#include "components_internal.h"
#include "focal_components.h"
#include "focal_layer_gl.h"

#include <string.h>

enum {
    HINT_HEIGHT = 36, HINT_RADIUS = 12, HINT_PADDING = 7, HINT_GAP = 8,
    PLATE = 26, PLATE_RADIUS = 6, HINT_TEXT = 21,
    CARD_RADIUS = 12, LABEL_TEXT = 30, NOTE_TEXT = 23, NOTE_WIDTH = 376, LABEL_WIDTH = 416,
};

/* `length` bytes of `text`, in the look's case, as layout text. */
static void line(const char *text, unsigned int length, unsigned int size, Clay_Color ink,
                 uint16_t font, Clay_TextElementConfigWrapMode wrap)
{
    char *copy = Focal_layoutText(length + 1);
    if (!copy || !length) return;
    memcpy(copy, text, length);
    copy[length] = 0;
    Focal_Material_textCase(Focal_theme()->material, copy);
    CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = copy}), CLAY_TEXT_CONFIG({
        .textColor = ink, .fontSize = size, .fontId = font, .wrapMode = wrap,
        .lineHeight = wrap == CLAY_TEXT_WRAP_WORDS ? 30 : 0}));
}

static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct Focal_KeyHintProps *props = context;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && props->delegate && props->delegate->tapped)
        props->delegate->tapped(props->context, props->item);
    return 1;
}

static void draw(struct Focal_KeyHintProps *props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_Material chip = Focal_Material_surface(theme->material,
        props->accent ? FOCAL_SURFACE_ACCENT : FOCAL_SURFACE_CHIP);
    const Clay_CornerRadius corners = Focal_Material_corners(theme->material, HINT_RADIUS);
    const Clay_ElementId id = props->id ? (Clay_ElementId){.id = props->id} : FOCAL_ID("key hint");
    FOCAL_LAYER(id,
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(HINT_HEIGHT)},
            .padding = {.left = HINT_PADDING, .right = props->label ? HINT_PADDING + 3 : HINT_PADDING},
            .childGap = HINT_GAP, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        FOCAL_MATERIAL_FILL(chip), .border = chip.edge, .cornerRadius = corners,
        .interactive = true) {
        Focal_Material_lines(chip, corners.topLeft);
        CLAY(FOCAL_ID("key"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(PLATE), CLAY_SIZING_FIXED(PLATE)},
                .padding = {.left = 4, .right = 4},
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->text,
            .cornerRadius = Focal_Material_corners(theme->material, PLATE_RADIUS),
        }) {
            if (props->glyph)
                line(props->glyph, strlen(props->glyph), HINT_TEXT, theme->text_selected,
                     FOCAL_LAYER_GL_FONT_BOLD, CLAY_TEXT_WRAP_NONE);
            else if (props->icon)
                CLAY(FOCAL_ID("icon"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(18), CLAY_SIZING_FIXED(18)}},
                    .backgroundColor = theme->text_selected,
                    .image = {.imageData = (void *)(uintptr_t)props->icon},
                }) {}
        }
        if (props->label) {
            CLAY(FOCAL_ID("label"), {
                .layout = {.childGap = 2, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            }) {
                const char *part = props->label;
                for (;;) {
                    const char *bar = strchr(part, '|');
                    const unsigned int length = bar ? (unsigned int)(bar - part) : strlen(part);
                    line(part, length, HINT_TEXT, theme->text, 0, CLAY_TEXT_WRAP_NONE);
                    if (!bar) break;
                    CLAY(FOCAL_IDI("bar", (uint32_t)(bar - props->label)), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(18)}},
                        .backgroundColor = theme->text,
                    }) {}
                    part = bar + 1;
                }
            }
        }
    }
    (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tapped, props);
}

void Focal_KeyHint(struct Focal_KeyHintProps props)
{
    FOCAL_COMPONENT(KeyHint) {
        struct Focal_KeyHintProps *kept = FOCAL_STATE(struct Focal_KeyHintProps);
        if (!kept) return;
        *kept = props;
        draw(kept);
    }
}

void Focal_PictureCard(struct Focal_PictureCardProps props)
{
    if (!props.text || !props.text[0]) return;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_Material chip = Focal_Material_surface(theme->material, FOCAL_SURFACE_CHIP);
    const Clay_CornerRadius corners = Focal_Material_corners(theme->material, CARD_RADIUS);
    const int note = props.kind == FOCAL_PICTURE_CARD_NOTE;
    CLAY(FOCAL_IDI("picture card", props.item), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0, note ? NOTE_WIDTH : LABEL_WIDTH),
                              CLAY_SIZING_FIT(0)},
            .padding = {14, 14, note ? 9 : 8, note ? 9 : 8}},
        FOCAL_MATERIAL_FILL(chip), .border = chip.edge, .cornerRadius = corners,
    }) {
        Focal_Material_lines(chip, corners.topLeft);
        line(props.text, strlen(props.text), note ? NOTE_TEXT : LABEL_TEXT, theme->text,
             note ? 0 : FOCAL_LAYER_GL_FONT_BOLD, CLAY_TEXT_WRAP_WORDS);
    }
}
