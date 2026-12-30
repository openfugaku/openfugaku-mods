#include "ListItem.h"
#include "components_internal.h"
#include "../lib/glyphs/include/x70_glyphs.h"
#include "x70_vectors.h"
#include <stdint.h>

#define ITEM_PART(part) FOCAL_IDI("part", part)
#define ITEM_GROW CLAY_SIZING_GROW(0)
#define ITEM_FIXED(size) CLAY_SIZING_FIXED(size)

/* A cell's label and tag come from the caller's row, which may be a by-value
 * or local struct; copy them into this pass's arena before Clay keeps them. */
static Clay_String item_text(Clay_String text)
{
    return Focal_text(text.chars, (unsigned int)text.length);
}

enum { ITEM_ROW, ITEM_CONTENT, ITEM_LEADING, ITEM_ICON,
       ITEM_LABEL, ITEM_LABEL_GAP, ITEM_SEPARATOR, ITEM_FIT_LABEL,
       ITEM_TAG_SPACE, ITEM_TAG, ITEM_LABEL_TEXT };

struct item_layout {
    const struct Focal_Row *row;
    Clay_String label, tag;
    Clay_Color label_color;
    Clay_Padding padding;
    unsigned int leading_space, icon_column, value_gap;
    unsigned short label_size;
    unsigned char kind, separator, clip_label, option, accent;
};

void Focal__listIcon(const struct Focal_Row *row, unsigned int role, unsigned char accent)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_ResolvedAsset asset = {0};
    const int resolved = Focal__resolveAsset(theme, role, &asset);
    unsigned int glyph_id = resolved && asset.kind == FOCAL_ASSET_KIND_GLYPH ?
        asset.id : !resolved ? row->icon_glyph : 0;
    if (row->kind == FOCAL_ROW_KIND_CHECKBOX_ON || row->kind == FOCAL_ROW_KIND_CHECKBOX_OFF) {
        FOCAL_CHECKBOX(.checked = row->kind == FOCAL_ROW_KIND_CHECKBOX_ON,
                       .accent = accent);
    } else if (glyph_id) {
        char *glyph = Focal_layoutText(5);
        Clay_String text = {
            .length = glyph ? (int32_t)x70_utf8_encode(glyph, glyph_id) : 0,
            .chars = glyph};
        if (glyph) CLAY_TEXT(text, CLAY_TEXT_CONFIG({
            .fontSize = theme->icon_size,
            .textColor = row->disabled ? theme->text_disabled : theme->text,
            .wrapMode = CLAY_TEXT_WRAP_NONE,
        }));
    } else if (asset.kind == FOCAL_ASSET_KIND_VECTOR ||
               asset.kind == FOCAL_ASSET_KIND_TAB_ICON || (!resolved && row->icon_vector)) {
        const unsigned int id = resolved ? asset.id : row->icon_vector;
        const unsigned int height = theme->icon_vector_height;
        unsigned int width = height, drawn_width, drawn_height = height;
        /* The row's own artwork, a stock icon the model handed over, is the
         * mask stock's menu palette draws: its ink is the row's text (a zero
         * tint draws it white) and the disabled row greys it. */
        const Clay_Color ink = !resolved ?
            (row->disabled ? theme->text_disabled : theme->text) : (Clay_Color){0, 0, 0, 0};
        if (x70_vectors_measure(id, height, &width)) width = height;
        drawn_width = width;
        /* A smaller picture keeps the cell, so that labels stay in line. */
        if (!resolved && row->icon_vector_height && row->icon_vector_height < height &&
            !x70_vectors_measure(id, row->icon_vector_height, &drawn_width))
            drawn_height = row->icon_vector_height;
        CLAY(FOCAL_ID("leading-cell"), {
            .layout = {.sizing = {ITEM_FIXED(theme->icon_vector_left + width),
                                  ITEM_FIXED(theme->icon_size)},
                       .padding = {.left = theme->icon_vector_left + (width - drawn_width) / 2,
                                   .top = theme->icon_vector_top + (height - drawn_height + 1) / 2}},
        }) {
            CLAY(FOCAL_ID("leading-vector"), {
                .layout = {.sizing = {ITEM_FIXED(drawn_width), ITEM_FIXED(drawn_height)}},
                .image = {.imageData = (void *)(uintptr_t)id},
                .backgroundColor = ink,
            }) {}
        }
    }
}

/* Fill the one declaration the row reuses for every element; Clay copies it
 * when the element is configured, and a declaration per element would not
 * fit the session stack. */
static __attribute__((noinline)) const Clay_ElementDeclaration *item_config(
    Clay_ElementDeclaration *config, unsigned int part,
    const struct item_layout *item, const struct Focal_Theme *theme)
{
    Clay_LayoutConfig *layout = &config->layout;
    *config = (Clay_ElementDeclaration){0};
    layout->sizing.width = ITEM_GROW;
    layout->sizing.height = ITEM_GROW;
    switch (part) {
    case ITEM_ROW:
        layout->padding = item->padding;
        layout->layoutDirection = CLAY_TOP_TO_BOTTOM;
        break;
    case ITEM_CONTENT:
        layout->childAlignment.y = CLAY_ALIGN_Y_CENTER;
        if (item->kind == FOCAL_ROW_KIND_CENTERED_CAPTION)
            layout->childAlignment.x = CLAY_ALIGN_X_CENTER;
        break;
    case ITEM_LEADING:
        layout->sizing.width = ITEM_FIXED(item->leading_space);
        break;
    case ITEM_ICON:
        /* Fit wide glyphs with the cached text metrics, retaining the
         * minimum column and a separate gap before the label. */
        layout->sizing.width = CLAY_SIZING_FIT(item->icon_column);
        layout->layoutDirection = CLAY_TOP_TO_BOTTOM;
        layout->childAlignment.y = CLAY_ALIGN_Y_CENTER;
        break;
    case ITEM_LABEL:
        layout->sizing.height = ITEM_FIXED(item->label_size);
        layout->padding.right = (uint16_t)(theme->value_gap + theme->label_value_clearance);
        /* A value column fixes the label's cell: the value follows it, left-aligned. */
        if (theme->value_column_left) {
            const unsigned int taken = item->leading_space + item->icon_column + item->value_gap;
            layout->sizing.width = ITEM_FIXED(theme->value_column_left > taken ?
                                              theme->value_column_left - taken : 0);
        }
        break;
    case ITEM_LABEL_TEXT:
        layout->childAlignment.y = CLAY_ALIGN_Y_TOP;
        /* The label shrinks so the value keeps its place; its one line of
         * text condenses to fit this clip, short of the gap (X70_FONT_FIT). */
        config->clip.horizontal = 1;
        config->clip.vertical = item->clip_label;
        break;
    case ITEM_FIT_LABEL:
        layout->sizing.width = CLAY_SIZING_FIT(0);
        layout->sizing.height = ITEM_FIXED(item->label_size);
        if (item->clip_label) {
            /* A long name condenses to stay in the row, clear of its tag. */
            layout->padding.right = theme->value_gap;
            config->clip.horizontal = 1;
        }
#ifdef XP4_TARGET
        /* A name wider than its popup or sheet condenses to fit, as a row's label does. */
        config->clip.horizontal = 1;
#endif
        break;
    case ITEM_LABEL_GAP:
        layout->sizing.width = ITEM_FIXED(item->value_gap);
        break;
    case ITEM_TAG_SPACE:
        layout->sizing.width = ITEM_GROW;
        break;
    case ITEM_TAG:
        config->clip.horizontal = 1;
        layout->sizing.width = CLAY_SIZING_FIT(0);
        layout->sizing.height = CLAY_SIZING_FIT(0);
        break;
    case ITEM_SEPARATOR:
        layout->sizing.height = ITEM_FIXED(theme->row_gap);
        config->backgroundColor = theme->separator;
        break;
    }
    return config;
}

#define ITEM_ELEMENT(id_, part_) \
    for (int item_open = (Clay__OpenElementWithId(id_), \
                          Clay__ConfigureOpenElementPtr( \
                              item_config(&config, (part_), &item, theme)), 1); \
         item_open; Clay__CloseElement(), item_open = 0)

#define FOCAL_ITEM_VALUE_INK .ink = props.ink.a || row->disabled || row->custom ? props.ink : props.value_ink,
#define FOCAL_ITEM_LABEL_COLOR (props.ink.a && !centered ? props.ink : \
    row->disabled || centered ? theme->text_disabled : theme->text)

void Focal_ListItem(struct Focal_ListItemProps props)
{
    FOCAL_COMPONENT(ListItem) {
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_Row *row = props.row;
    if (!row || !theme) return;
    const int grouped_page = props.appearance == FOCAL_LIST_ITEM_GROUPED_PAGE;
    const int page = grouped_page || props.appearance == FOCAL_LIST_ITEM_PAGE;
    const int option = props.appearance == FOCAL_LIST_ITEM_OPTION;
    const int grouped = grouped_page || props.appearance == FOCAL_LIST_ITEM_GROUPED;
    const int centered = !option && row->kind == FOCAL_ROW_KIND_CENTERED_CAPTION;
    const int icon = row->value_differs || row->icon_role || row->icon_vector || row->icon_glyph ||
        row->kind == FOCAL_ROW_KIND_CHECKBOX_ON || row->kind == FOCAL_ROW_KIND_CHECKBOX_OFF;
    const int reserve_icon = !option && !centered &&
        (icon || (!page && theme->reserve_empty_row_icon));
    const struct item_layout item = {
        .row = row,
        .label = Focal_modelString(centered ? &row->value : &row->label),
        .tag = option ? Focal_modelString(&row->value) : (Clay_String){0},
        .label_color = row->label_secondary && !row->disabled && !centered ?
            theme->group.secondary : FOCAL_ITEM_LABEL_COLOR,
        .label_size = row->label_secondary ? theme->group.detail_size : theme->text_size,
        .padding = {.right = option ? (row->opens ? 0 : row->value.utf8[0] ?
             theme->popup_tag_right : theme->popup_label_right) :
             centered ? theme->value_padding_right + theme->chevron_width : 0},
        .leading_space = option || centered ? 0 :
             page ? theme->page_row_padding_left : theme->row_padding_left,
        .icon_column = reserve_icon ? theme->icon_column_width : 0,
        .value_gap = theme->value_gap,
        .kind = option ? FOCAL_ROW_KIND_STANDARD : row->kind,
        .separator = !option && !grouped
#ifdef XP4_TARGET
            && !props.no_separator
#endif
            , .clip_label = props.clip_label,
        .option = option, .accent = props.accent,
    };
    Clay_ElementDeclaration config;
    /* Stock draws some labels condensed (its catalog's scale_x). */
    uint16_t label_font = (uint16_t)X70_FONT_CONDENSED(
        0, X70_FONT_CONDENSE_PERCENT(option || centered ? 0 : row->label_width));
    const uint16_t tracking = (uint16_t)(!centered && !row->label_width &&
#ifdef XP4_TARGET
        !option &&
#endif
        Focal__trackable(item.label.chars, item.label.length) ? theme->row_letter_spacing : 0);
    Clay_TextElementConfig text_config = {
        .fontSize = item.label_size, .textColor = item.label_color,
        .fontId = label_font, .wrapMode = CLAY_TEXT_WRAP_NONE,
#ifndef XP4_TARGET
        .letterSpacing = tracking,
#endif
    };
    Clay_TextElementConfig clipped_label_config = {
        .fontSize = item.label_size, .textColor = item.label_color,
        .fontId = (uint16_t)(label_font | X70_FONT_FIT), .wrapMode = CLAY_TEXT_WRAP_NONE,
        .letterSpacing = tracking,
    };
    if (item.kind == FOCAL_ROW_KIND_CENTERED_CAPTION) {
        ITEM_ELEMENT(FOCAL_ID("row"), ITEM_ROW) {
            if (item.separator) ITEM_ELEMENT(ITEM_PART(6), ITEM_SEPARATOR) {}
            ITEM_ELEMENT(ITEM_PART(0), ITEM_CONTENT) {
                if (item.label.length) CLAY_TEXT(item_text(item.label), text_config);
            }
        }
    } else {
    ITEM_ELEMENT(FOCAL_ID("row"), ITEM_ROW) {
        if (item.separator) ITEM_ELEMENT(ITEM_PART(6), ITEM_SEPARATOR) {}
        ITEM_ELEMENT(ITEM_PART(0), ITEM_CONTENT) {
            ITEM_ELEMENT(ITEM_PART(2), ITEM_LEADING) {}
            if (item.icon_column) {
                ITEM_ELEMENT(ITEM_PART(3), ITEM_ICON) {
                    if (row->value_differs) {
                        CLAY(FOCAL_ID("difference"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10)}},
                            .backgroundColor = theme->accent_red,
                            .cornerRadius = CLAY_CORNER_RADIUS(5),
                        }) {}
                    } else {
                        Focal__listIcon(row, row->icon_role, item.accent);
                    }
                }
            }
            if (item.label.length && !item.option) {
                ITEM_ELEMENT(FOCAL_ID("label"), ITEM_LABEL) {
                    ITEM_ELEMENT(ITEM_PART(9), ITEM_LABEL_TEXT) {
                        CLAY_TEXT(item_text(item.label), clipped_label_config);
                    }
                }
            } else if (item.label.length) {
                ITEM_ELEMENT(FOCAL_ID("label"), ITEM_FIT_LABEL) {
                    int condense = item.clip_label;
#ifdef XP4_TARGET
                    condense = 1;
#endif
                    if (condense) CLAY_TEXT(item_text(item.label), clipped_label_config);
                    else CLAY_TEXT(item_text(item.label), text_config);
                }
            }
            if (item.tag.length || (item.option && row->opens))
                ITEM_ELEMENT(ITEM_PART(7), ITEM_TAG_SPACE) {}
            if (item.tag.length) {
                ITEM_ELEMENT(FOCAL_ID("tag"), ITEM_TAG) {
                    CLAY_TEXT(item_text(item.tag), CLAY_TEXT_CONFIG({
                        .fontId = X70_FONT_FIT, .fontSize = theme->popup_tag_size,
                        .textColor = theme->popup_tag,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
            if (item.option && row->opens) {
                const struct Focal_Row disclosure = {.opens = 1, .disabled = row->disabled};
                ITEM_ELEMENT(FOCAL_ID("disclosure-gap"), ITEM_LABEL_GAP) {}
                FOCAL_VALUE(.row = &disclosure);
            }
            if (!item.option) {
                const struct Focal_Row *value_row = item.row;
                int has_value = value_row &&
                    (Focal_modelString(&value_row->value).length ||
                     value_row->value_vector_role || value_row->value_icon_role ||
                     value_row->value_vector ||
                     value_row->opens || props.force_disclosure);
                if (has_value) {
                    ITEM_ELEMENT(FOCAL_ID("value-gap"),
                                 ITEM_LABEL_GAP) {}
                }
                FOCAL_VALUE(.row = value_row, FOCAL_ITEM_VALUE_INK .disclosure = props.disclosure,
                            .force_disclosure = props.force_disclosure);
            }
        }
    }
    }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Menu and option rows",
              .description = "Three rows show a setting with a value and disclosure, a checked setting, and a disabled option.", .height = 238) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        static const struct Focal_Row menu = {
            .label = {.utf8 = "IMAGE SIZE"}, .value = {.utf8 = "L 3:2"}, .opens = 1,
        };
        static const struct Focal_Row saved = {
            .label = {.utf8 = "AUTO ISO"}, .kind = FOCAL_ROW_KIND_CHECKBOX_ON,
        };
        static const struct Focal_Row disabled = {.label = {.utf8 = "RAW"}, .disabled = 1};
        FOCAL_KEYED("menu") FOCAL_LIST_ITEM(.row = &menu, .appearance = FOCAL_LIST_ITEM_MENU);
        FOCAL_KEYED("saved") FOCAL_LIST_ITEM(.row = &saved, .appearance = FOCAL_LIST_ITEM_MENU);
        FOCAL_KEYED("disabled") FOCAL_LIST_ITEM(.row = &disabled, .appearance = FOCAL_LIST_ITEM_OPTION);
    }
}
#endif
