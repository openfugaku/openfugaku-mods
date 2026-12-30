#include "Value.h"
#include "components_internal.h"
#include "../lib/glyphs/include/x70_glyphs.h"
#include "x70_vectors.h"
#include <stdint.h>

/* Bodies without lib/vectors' ink bounds keep the measured width. */
extern int x70_vectors_ink_bounds(unsigned int id, unsigned int height,
                                  unsigned int canvas_width, unsigned int canvas_height,
                                  unsigned int *left, unsigned int *top,
                                  unsigned int *right, unsigned int *bottom) __attribute__((weak));

/* XP4's stock-like menus space a value only inside its column. */
#ifdef XP4_TARGET
#define VALUE_TRACKING
#define VALUE_END 0
#else
/* The last letter's spacing stays inside a clip, or the text condenses to fit without it. */
#define VALUE_END tracking
#define VALUE_TRACKING .letterSpacing = tracking,
#endif

/* The width from the artwork's left edge to its painted right edge. A few
 * ids at a time are on screen: a small cache saves re-reading their paths
 * at every layout. */
static unsigned int value_painted_width(unsigned int id, unsigned int height, unsigned int width)
{
    static struct { unsigned int id, height, width, painted; } cache[4];
    static unsigned int next;
    for (unsigned int i = 0; i < sizeof cache / sizeof cache[0]; ++i)
        if (cache[i].id == id && cache[i].height == height && cache[i].width == width)
            return cache[i].painted;
    unsigned int left, top, right = width, bottom, painted = width;
    if (x70_vectors_ink_bounds &&
        !x70_vectors_ink_bounds(id, height, width, height, &left, &top, &right, &bottom) &&
        right > 0 && right < width)
        painted = right;
    cache[next].id = id, cache[next].height = height;
    cache[next].width = width, cache[next].painted = painted;
    next = (next + 1u) % (sizeof cache / sizeof cache[0]);
    return painted;
}

void Focal_Value(struct Focal_ValueProps props)
{
    if (!props.row) return;
    const struct Focal_Row *row = props.row;
    const unsigned int index = props.index;
    FOCAL_COMPONENT(Value) {
    FOCAL_KEYED(index) {
    const struct Focal_Theme *theme = Focal_theme();
    const int custom = row->custom && !row->disabled;
    const int marked = custom && theme->custom_setting_text.a;
    Clay_Color color = row->disabled ? theme->text_disabled :
        marked ? theme->custom_setting_text : theme->text;
    if (props.ink.a) color = props.ink;
    Clay_String value = Focal_modelString(&row->value);
    Clay_String contents = Focal_text(value.chars, (unsigned int)value.length);
    const uint16_t tracking = (uint16_t)(Focal__trackable(contents.chars, contents.length) ?
                                         theme->row_letter_spacing : 0);
    const uint16_t widest = row->value_max_width && theme->value_width_limit ?
        theme->value_width_limit : row->value_max_width;
    struct Focal_ResolvedAsset vector_asset = {0}, icon_asset = {0};
    struct Focal_ResolvedAsset chevron_asset = {0};
    /* The disclosure role draws the owned chevron, never a stock vector. */
    int chevron_vector = row->value_vector_role == FOCAL_ASSET_CHEVRON;
    int has_vector = !chevron_vector &&
        Focal__resolveAsset(theme, row->value_vector_role, &vector_asset) &&
        (vector_asset.kind == FOCAL_ASSET_KIND_VECTOR ||
         vector_asset.kind == FOCAL_ASSET_KIND_TAB_ICON);
    unsigned int vector_height = theme->text_size, vector_width = vector_height;
    /* Unmapped artwork, such as the reason a held row shows, draws at icon
     * height. */
    if (!has_vector && !chevron_vector && row->value_vector) {
        vector_asset.id = row->value_vector;
        vector_height = theme->icon_vector_height;
        has_vector = 1;
    }
    if (has_vector) {
        /* Stock's face indicator is a 60 by 48 resource, not a square glyph. */
        if (row->value_vector_role == FOCAL_ASSET_FACE_DETECTION)
            vector_height = (theme->icon_vector_height * 48u + 15u) / 30u;
        if (x70_vectors_measure(vector_asset.id, vector_height, &vector_width))
            vector_width = vector_height;
    }
    const unsigned int slot_width = row->value_vector_trim && has_vector ?
        value_painted_width(vector_asset.id, vector_height, vector_width) : vector_width;
    int chevron_icon = row->value_icon_role == FOCAL_ASSET_CHEVRON;
    int has_icon = !chevron_icon && Focal__resolveAsset(theme, row->value_icon_role, &icon_asset);
    /* A stock caption's own pictogram, moved out of the text (the X-T20's
     * photometry value): drawn as text before the value, a gap apart. */
    int show_glyph = row->value_glyph != 0;
    char *value_glyph_text = show_glyph ? Focal_layoutText(5) : 0;
    int value_glyph_length = value_glyph_text ?
        x70_utf8_encode(value_glyph_text, row->value_glyph) : 0;
    /* Every row that opens something shows its chevron, after any value. */
    int show_value_chevron = chevron_icon || chevron_vector || row->opens || props.force_disclosure;
    int show_value_icon = has_vector || has_icon || show_value_chevron;
    int show_glyph_icon = has_icon && icon_asset.kind == FOCAL_ASSET_KIND_GLYPH;
    char *icon_text = show_glyph_icon ? Focal_layoutText(5) : 0;
    int icon_length = icon_text ? x70_utf8_encode(icon_text, icon_asset.id) : 0;
    /* Stock pictograms can arrive as text or as their own artwork. Use the
     * row's content even when the layout could not copy its text or glyph. */
    int has_value = value.length || has_vector || show_glyph || show_glyph_icon;
    /* A chevron or value icon stops short of the scrollbar's track at its
     * widest (while scrubbing), so the two never touch. */
    int right_padding = (contents.length || show_value_icon || value_glyph_length) ?
        (show_value_icon ? theme->scrollbar_inset + theme->scrollbar_picked_width :
         theme->value_padding_right) : 0;
    /* A value column with its chevron at the row's edge: the value stays at
     * the column and the chevron goes to the right, the space between them. */
    const int chevron_right = show_value_chevron && theme->value_column_left &&
        theme->value_column_chevron_right;
    /* There the chevron may stand closer to the edge than the scrollbar's
     * track, where the body's stock chevron does. */
    if (chevron_right && theme->value_column_chevron_inset)
        right_padding = theme->value_column_chevron_inset;
    CLAY(FOCAL_ID("slot"), {
        .layout = {
            .sizing = {chevron_right ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .padding = {0, right_padding, 0, 0},
            .childAlignment = {.x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER},
        },
    }) {
        CLAY(FOCAL_ID("group"), {
            .layout = {
                .sizing = {chevron_right ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .childGap = value_glyph_length ? theme->popup_icon_gap :
                    show_value_icon ? theme->value_gap : 0,
                .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
            },
        }) {
            if (value_glyph_length) {
                Clay_String glyph = {.length = value_glyph_length, .chars = value_glyph_text};
                CLAY(FOCAL_ID("value-glyph"), {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIT(0),
                                   CLAY_SIZING_FIXED(theme->text_size)},
                        .childAlignment = {
                            .x = CLAY_ALIGN_X_CENTER,
                            .y = CLAY_ALIGN_Y_CENTER,
                        },
                    },
                }) {
                    CLAY_TEXT(glyph, CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size,
                        .textColor = color,
                        .wrapMode = CLAY_TEXT_WRAP_NONE,
                        .textAlignment = CLAY_TEXT_ALIGN_CENTER,
                    }));
                }
            }
            if (has_vector) {
                const Clay_ElementDeclaration art = {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIXED(vector_width),
                                   CLAY_SIZING_FIXED(vector_height)},
                    },
                    /* A zero tint draws the artwork as it is; a theme that dims values dims it too. */
                    .backgroundColor = custom || (theme->value_ink.a && !row->disabled) ? color :
                        (Clay_Color){0, 0, 0, 0},
                    .image = {.imageData = (void *)(uintptr_t)vector_asset.id},
                };
                if (slot_width != vector_width) {
                    /* A trimmed canvas: the slot is the painted width and the
                     * artwork's empty right part reaches past it, undrawn. */
                    CLAY(FOCAL_ID("vector-slot"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(slot_width),
                                              CLAY_SIZING_FIXED(vector_height)}},
                    }) {
                        CLAY(FOCAL_ID("vector"), art) {}
                    }
                } else {
                    CLAY(FOCAL_ID("vector"), art) {}
                }
                /* A value with its artwork and its own caption (the LUT film
                 * row's badge and "LUT - name") shows both, artwork first. */
                if (contents.length) {
                    if (widest) {
                        CLAY(FOCAL_ID("after-art-bounded"), {
                            .layout = {.sizing = {CLAY_SIZING_FIT(0, widest),
                                                  CLAY_SIZING_FIXED(theme->text_size)},
                                       .padding = {.right = VALUE_END}},
                            .clip = {.horizontal = true},
                        }) {
                            CLAY_TEXT(contents, CLAY_TEXT_CONFIG({
                                VALUE_TRACKING .fontSize = theme->text_size, .fontId = X70_FONT_FIT,
                                .textColor = color, .wrapMode = CLAY_TEXT_WRAP_NONE,
                            }));
                        }
                    } else {
                        CLAY_TEXT(contents, CLAY_TEXT_CONFIG({
                            VALUE_TRACKING .fontSize = theme->text_size, .textColor = color,
                            .wrapMode = CLAY_TEXT_WRAP_NONE,
                        }));
                    }
                }
            } else if (!has_vector && contents.length && theme->value_column_width) {
                /* A value column condenses its text into the column's width. */
                CLAY(FOCAL_ID("column"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0, theme->value_column_width),
                                          CLAY_SIZING_FIXED(theme->text_size)},
                                       .padding = {.right = VALUE_END}},
                    .clip = {.horizontal = true},
                }) {
                    CLAY_TEXT(contents, CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size,
                        .textColor = color,
                        .fontId = X70_FONT_FIT,
                        .letterSpacing = tracking,
                        .wrapMode = CLAY_TEXT_WRAP_NONE,
                    }));
                }
            } else if (!has_vector && contents.length && widest) {
                /* Fit long captions inside the bounded value column. */
                CLAY(FOCAL_ID("bounded"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0, widest),
                                          CLAY_SIZING_FIXED(theme->text_size)},
                                       .padding = {.right = VALUE_END}},
                    .clip = {.horizontal = true},
                }) {
                    CLAY_TEXT(contents, CLAY_TEXT_CONFIG({
                        VALUE_TRACKING .fontSize = theme->text_size,
                        .fontId = X70_FONT_FIT,
                        .textColor = color,
                        .wrapMode = CLAY_TEXT_WRAP_NONE,
                    }));
                }
            } else if (!has_vector && contents.length) {
                /* The value is one line: its cell keeps that width, so a crowded row condenses its
                 * label instead of pushing the disclosure off the screen. Clay alone would shrink
                 * the cell to the longest word. */
                Clay_TextElementConfig value_config = {
                    VALUE_TRACKING .fontSize = theme->text_size,
                    .textColor = color,
                    .wrapMode = CLAY_TEXT_WRAP_NONE,
                };
                const float value_width = Focal_measureText((Clay_StringSlice){
                    .length = contents.length, .chars = contents.chars, .baseChars = contents.chars,
                }, &value_config).width;
                CLAY(FOCAL_ID("text"), {.layout = {.sizing = {CLAY_SIZING_FIXED(value_width),
                                                              CLAY_SIZING_FIT(0)}}}) {
                    CLAY_TEXT(contents, value_config);
                }
            }
            if (icon_length) {
                Clay_String icon = {
                    .length = icon_length,
                    .chars = icon_text,
                };
                CLAY(FOCAL_ID("icon"), {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIT(theme->chevron_width),
                                   CLAY_SIZING_FIXED(theme->text_size)},
                        .childAlignment = {
                            .x = CLAY_ALIGN_X_CENTER,
                            .y = CLAY_ALIGN_Y_CENTER,
                        },
                    },
                }) {
                    CLAY_TEXT(icon, CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size,
                        .textColor = color,
                        .wrapMode = CLAY_TEXT_WRAP_NONE,
                        .textAlignment = CLAY_TEXT_ALIGN_CENTER,
                    }));
                }
            }
            if (chevron_right) {
                CLAY(FOCAL_ID("chevron-space"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
                }) {}
            }
            if (show_value_chevron) {
                /* The slot keeps the chevron's width. Its top-to-bottom layout
                 * centers the disclosure across the slot, which may be narrower:
                 * Clay centers a cross-axis child that overflows its parent. */
                CLAY(FOCAL_ID("chevron"), {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIXED(theme->chevron_width),
                                   CLAY_SIZING_GROW(0, theme->chevron_height)},
                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                        .childAlignment = {
                            .x = CLAY_ALIGN_X_CENTER,
                            .y = CLAY_ALIGN_Y_CENTER,
                        },
                    },
                }) {
                    (void)Focal__resolveAsset(theme, FOCAL_ASSET_CHEVRON,
                                                  &chevron_asset);
                    CLAY(FOCAL_ID("disclosure"), {
                        .interactive = true,
                        .layout = {
                            .sizing = {CLAY_SIZING_FIXED(theme->disclosure_size),
                                       CLAY_SIZING_FIXED(theme->disclosure_size)},
                        },
                        /* A carried row with no value shows it on its chevron. */
                        .backgroundColor = marked && !has_value ? theme->custom_setting_text :
                            props.disclosure.a ? props.disclosure : theme->disclosure,
                        .image = {
                            .imageData = (void *)(uintptr_t)chevron_asset.id,
                        },
                    }) {}
                }
            }
        }
    }
    }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Values in image settings",
              .description = "The value cell displays ordinary text, a custom-setting value, and a vector status mark.", .height = 192) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        static const struct Focal_Row values[] = {
            {.value = {.utf8 = "FINE"}},
            {.value = {.utf8 = "Classic Chrome"}, .custom = 1},
            {.value_vector = X70_ICON_LOCK},
        };
        SDK_PREVIEW_ROW("quality", 44, .childGap = 20) {
            SDK_PREVIEW_LABEL("IMAGE QUALITY");
            FOCAL_VALUE(.row = &values[0]);
        }
        SDK_PREVIEW_ROW("simulation", 44, .childGap = 20) {
            SDK_PREVIEW_LABEL("FILM SIMULATION");
            FOCAL_VALUE(.row = &values[1], .index = 1);
        }
        SDK_PREVIEW_ROW("protection", 44, .childGap = 20) {
            SDK_PREVIEW_LABEL("PROTECT");
            FOCAL_VALUE(.row = &values[2], .index = 2);
        }
    }
}
#endif
