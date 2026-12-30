/* A key's cap in a hint: its words on a filled or outlined cap, or its picture.
 * Every hint draws it: the key action row and the text keyboard. */
#ifndef FOCAL_KEY_CAP_H
#define FOCAL_KEY_CAP_H

#include "components_internal.h"

#include <stdint.h>
#include <string.h>

/* A size of a hint, in the look's scale. */
static inline float key_cap_scaled(const struct Focal_Theme *theme, unsigned int size)
{
    const unsigned int percent = theme->overlay_percent;
    return (float)(percent ? (size * percent + 50u) / 100u : size);
}

/* The cap stays inside the row at the largest look. */
static inline float key_cap_height(const struct Focal_Theme *theme)
{
    const float height = key_cap_scaled(theme, theme->key_action.cap_height);
    const float most = (float)theme->key_action.height - 8.0f;
    return height > most ? most : height;
}

static inline Clay_TextElementConfig key_cap_text(const struct Focal_Theme *theme)
{
    return (Clay_TextElementConfig){
        .fontSize = (uint16_t)key_cap_scaled(theme, theme->key_action.cap_size), .letterSpacing = 1,
        .textColor = theme->key_action.key_text, .wrapMode = CLAY_TEXT_WRAP_NONE};
}

static inline float key_cap_width(const struct Focal_KeyCaption *key, const struct Focal_Theme *theme)
{
    const float height = key_cap_height(theme);
    if (key->vector) return height;
    Clay_TextElementConfig config = key_cap_text(theme);
    const Clay_StringSlice text = {.chars = key->label, .baseChars = key->label,
        .length = (int32_t)strlen(key->label)};
    const float width = Focal_measureText(text, &config).width + 2.0f * theme->key_action.cap_padding;
    return width > height ? width : height;
}

static inline void key_cap(Clay_ElementId id, const struct Focal_KeyCaption *key,
                           const struct Focal_Theme *theme)
{
    const struct Focal_KeyActionStyle *style = &theme->key_action;
    const float height = key_cap_height(theme);
    if (key->vector) {
        CLAY(id, {
            .layout = {.sizing = {CLAY_SIZING_FIXED(height), CLAY_SIZING_FIXED(height)}},
            .image = {.imageData = (void *)(uintptr_t)key->vector},
            .backgroundColor = {255, 255, 255, 255},
        }) {}
        return;
    }
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIT(height), CLAY_SIZING_FIXED(height)},
                   .padding = {style->cap_padding, style->cap_padding, 0, 0},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = style->key_background,
        .border = {.color = style->key_border, .width = CLAY_BORDER_ALL(style->key_border.a != 0)},
    }) {
        CLAY_TEXT(Focal_text(key->label, (unsigned int)strlen(key->label)),
                  CLAY_TEXT_CONFIG(key_cap_text(theme)));
    }
}

#endif
