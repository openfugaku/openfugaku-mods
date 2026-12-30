#include "LinkChip.h"
#include "components_internal.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include <string.h>

static float label_width(const char *label, unsigned int size)
{
    if (!label) return 0;
    Clay_TextElementConfig config = {.fontSize = size, .wrapMode = CLAY_TEXT_WRAP_NONE};
    return Focal_measureText((Clay_StringSlice){.chars = label, .baseChars = label,
        .length = (int32_t)strlen(label)}, &config).width;
}
static float icon_size(const struct Focal_LinkChipStyle *style) { return (float)style->font_size * 0.7f; }
static int is_glyph(unsigned int icon)
{
    /* A theme without an asset table keeps the BMP as glyphs. */
    unsigned int last = Focal_theme() ? Focal__glyphLast(Focal_theme()) : 0;
    return icon && icon <= (last ? last : 0xffffu);
}
static unsigned int glyph_size(const struct Focal_LinkChipStyle *style)
{
    return (unsigned int)(icon_size(style) * 1.25f + 0.5f);
}
static float icon_width(unsigned int icon, const struct Focal_LinkChipStyle *style)
{
    float width = icon_size(style);
    if (is_glyph(icon)) {
        char bytes[5];
        int length = x70_utf8_encode(bytes, icon);
        Clay_TextElementConfig config = {.fontSize = glyph_size(style), .wrapMode = CLAY_TEXT_WRAP_NONE};
        float measured = Focal_measureText((Clay_StringSlice){.chars = bytes, .baseChars = bytes,
            .length = length}, &config).width;
        if (measured > width) width = measured;
    }
    return width;
}
float Focal_LinkChip_width(const char *label, unsigned int icon,
                           const struct Focal_LinkChipStyle *style)
{
    if (!style) return 0;
    return 2 * style->padding_x + label_width(label, style->font_size) + icon_size(style) +
        (icon ? icon_width(icon, style) + 2 * style->gap : style->gap);
}
void Focal_LinkChip(Clay_ElementId id, const char *label, unsigned int icon,
                    const struct Focal_LinkChipStyle *style)
{
    if (!style) return;
    if (!label) label = "";
    float size = icon_size(style);
    FOCAL_COMPONENT(LinkChip) { FOCAL_KEYED(id.id) {
        CLAY(id, {.layout = {.sizing = {CLAY_SIZING_FIXED(Focal_LinkChip_width(label, icon, style)),
                                          CLAY_SIZING_FIXED(style->height)},
                              .layoutDirection = CLAY_LEFT_TO_RIGHT,
                              .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                   .backgroundColor = style->background,
                   .cornerRadius = CLAY_CORNER_RADIUS(style->radius),
                   .interactive = true}) {
            CLAY(FOCAL_ID("left"), {.layout = {.sizing = {CLAY_SIZING_FIXED(style->padding_x), CLAY_SIZING_FIXED(1)}}}) {}
            if (icon) {
                if (is_glyph(icon)) {
                    char *encoded = Focal_layoutText(5);
                    int n = encoded ? x70_utf8_encode(encoded, icon) : 0;
                    Clay_String s = {.chars = encoded, .length = n};
                    CLAY(FOCAL_ID("glyph"), {.layout = {.sizing = {CLAY_SIZING_FIXED(icon_width(icon, style)), CLAY_SIZING_FIXED(glyph_size(style))},
                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}}}) {
                        if (n) CLAY_TEXT(s, CLAY_TEXT_CONFIG({.fontSize = (uint16_t)glyph_size(style),
                            .textColor = style->ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    }
                } else {
                    CLAY(FOCAL_ID("icon"), {.layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
                        .backgroundColor = style->ink, .image = {.imageData = (void *)(uintptr_t)icon}}) {}
                }
                CLAY(FOCAL_ID("gap1"), {.layout = {.sizing = {CLAY_SIZING_FIXED(style->gap), CLAY_SIZING_FIXED(1)}}}) {}
            }
            Clay_String s = {.chars = label, .length = (int32_t)strlen(label)};
            CLAY_TEXT(s, CLAY_TEXT_CONFIG({.fontSize = style->font_size, .textColor = style->ink,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY(FOCAL_ID("gap2"), {.layout = {.sizing = {CLAY_SIZING_FIXED(style->gap), CLAY_SIZING_FIXED(1)}}}) {}
            CLAY(FOCAL_ID("chevron"), {.layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
                .backgroundColor = style->chevron, .image = {.imageData = (void *)(uintptr_t)X70_ICON_DOUBLE_CHEVRON}}) {}
        }
    } }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Connection shortcuts",
              .description = "A protected network chip with a lock icon sits beside a text-only settings shortcut.", .height = 120) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        static const struct Focal_LinkChipStyle style = {
            .background = {63, 68, 77, 255}, .ink = {255, 255, 255, 255},
            .chevron = {190, 197, 210, 255}, .height = 52, .radius = 18,
            .padding_x = 18, .gap = 10, .font_size = 25,
        };
        SDK_PREVIEW_ROW("links", 68, .childGap = 18) {
            Focal_LinkChip(FOCAL_ID("network"), "Studio Wi-Fi", X70_ICON_LOCK, &style);
            Focal_LinkChip(FOCAL_ID("settings"), "Connection Settings", 0, &style);
        }
    }
}
#endif
