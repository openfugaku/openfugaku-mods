#include "Group.h"
#include "Checkmark.h"
#include "ListItem.h"
#include "Value.h"
#include "components_internal.h"
#include <stdint.h>

#define GROUP_GROW CLAY_SIZING_GROW(0)
#define GROUP_FIXED(size) CLAY_SIZING_FIXED(size)

/* Props hold the caller's strings, which may live in its stack frame. */
static Clay_String group_text(const char *utf8)
{
    unsigned int length = 0;
    while (utf8 && utf8[length]) ++length;
    return length ? Focal_text(utf8, length) : (Clay_String){0};
}

void Focal_Group_open(struct Focal_GroupProps props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupStyle *style = props.style ? props.style : &theme->group;
    const unsigned short radius = props.rounded ? style->corner_radius : 0;
    Clay__OpenElementWithId(FOCAL_ID("group"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {
            .sizing = {GROUP_GROW, CLAY_SIZING_FIT(0)},
            .padding = {style->margin, style->margin, 0, props.fragment ? 0 : style->group_gap},
        },
    });
    Clay__OpenElementWithId(FOCAL_ID("card"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {
            .sizing = {GROUP_GROW, CLAY_SIZING_FIT(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
        },
        .backgroundColor = props.fragment ? (Clay_Color){0} : style->group,
        .cornerRadius = CLAY_CORNER_RADIUS(radius),
    });
}

void Focal_Group_close(void)
{
    Clay__CloseElement();
    Clay__CloseElement();
}

static void group_swatch(const struct Focal_GroupStyle *style, Clay_Color color)
{
    CLAY(FOCAL_ID("swatch"), {
        .layout = {
            .sizing = {GROUP_FIXED(style->swatch_width),
                       GROUP_FIXED(style->row_height - 2u * style->swatch_inset)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .padding = CLAY_PADDING_ALL(1),
        },
        .backgroundColor = color,
        .border = {.color = style->swatch_border, .width = CLAY_BORDER_ALL(1)},
    }) {
        CLAY(FOCAL_ID("swatch-highlight"), {
            .layout = {.sizing = {GROUP_GROW, GROUP_FIXED(1)}},
            .backgroundColor = style->swatch_highlight,
        }) {}
        CLAY(FOCAL_ID("swatch-face"), {.layout = {.sizing = {GROUP_GROW, GROUP_GROW}}}) {}
        CLAY(FOCAL_ID("swatch-shade"), {
            .layout = {.sizing = {GROUP_GROW, GROUP_FIXED(2)}},
            .backgroundColor = style->swatch_shade,
        }) {}
    }
}

static void group_disclosure(const struct Focal_GroupStyle *style, Clay_Color color,
                             unsigned char disabled)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_ResolvedAsset chevron = {0};
    const int art = Focal__resolveAsset(theme, FOCAL_ASSET_CHEVRON, &chevron);
    CLAY(FOCAL_ID("chevron"), {
        .layout = {
            .sizing = {GROUP_FIXED(style->disclosure_width), CLAY_SIZING_FIT(0)},
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER},
        },
    }) {
        if (art) CLAY(FOCAL_ID("disclosure"), {
            .layout = {.sizing = {GROUP_FIXED(theme->disclosure_size),
                                  GROUP_FIXED(theme->disclosure_size)}},
            .backgroundColor = disabled ? style->dim : color,
            .image = {.imageData = (void *)(uintptr_t)chevron.id},
        }) {}
    }
}

void Focal_GroupDisclosure(Clay_Color ink)
{
    const struct Focal_Theme *theme = Focal_theme();
    group_disclosure(&theme->group, ink.a ? ink : theme->disclosure, 0);
}

/* The last layout's theme dims values, so its rows have a value layer. The highlight moves
 * between layouts, without a theme: this spares other themes a failed lookup on every frame. */
static unsigned char values_dimmed;

static void grouped_menu_item(const struct Focal_GroupRowProps *props,
                              const struct Focal_GroupStyle *style, const struct Focal_Theme *theme)
{
    if (props->highlight) {
        values_dimmed = theme->value_ink.a != 0;
        FOCAL_LAYER(((Clay_ElementId){.id = props->highlight}),
            .layout = {.sizing = {GROUP_GROW, GROUP_GROW},
                       .padding = {.left = theme->focus_stripe_inset}},
            .backgroundColor = style->focus) {
            /* Inside the highlight, so it moves with it. */
            FOCAL_LAYER(((Clay_ElementId){.id = Focal_childID(props->highlight, 1)}),
                .layout = {.sizing = {GROUP_FIXED(theme->focus_stripe_width), GROUP_GROW}},
                .backgroundColor = Focal_Theme_accent(theme, props->accent)) {}
        }
    }
    CLAY(FOCAL_ID("menu-content"), {
        .layout = {.sizing = {GROUP_GROW, GROUP_GROW}},
        .floating = {.attachTo = props->highlight ? CLAY_ATTACH_TO_PARENT : 0, .zIndex = 2},
    }) {
        FOCAL_LIST_ITEM(.row = props->menu_row, .appearance = props->page_row ?
            FOCAL_LIST_ITEM_GROUPED_PAGE : FOCAL_LIST_ITEM_GROUPED,
            .accent = props->accent, .clip_label = 1,
            .disclosure = props->ink.a ? props->ink : props->disclosure,
            .force_disclosure = props->opens, .ink = props->ink,
            .value_ink = props->highlight ? theme->value_ink : (Clay_Color){0});
    }
    /* The focused row's value in the row's own ink, over the dimmer one: a layer beside the focus
     * bar's, so that moving the focus composes layers and lays out nothing. */
    const struct Focal_Row *row = props->menu_row;
    if (props->highlight && theme->value_ink.a && !props->ink.a && !row->disabled && !row->custom &&
        (Focal_modelString(&row->value).length || row->value_glyph || row->value_icon_role ||
         row->value_vector_role || row->value_vector)) {
        FOCAL_LAYER(((Clay_ElementId){.id = Focal_childID(props->highlight, 2)}),
            .layout = {.sizing = {GROUP_GROW, GROUP_GROW}, .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 3}) {
            FOCAL_VALUE(.row = row, .disclosure = props->disclosure,
                        .force_disclosure = props->opens, .ink = theme->text);
        }
    }
}

void Focal_GroupRow_highlight(uint32_t id, float opacity, int stripe)
{
    const uint16_t face = Focal_Layer_index(id);
    if (face == FOCAL_LAYER_NONE) return;
    Focal_setLayerOpacity(face, opacity);
    const uint16_t strip = Focal_Layer_index(Focal_childID(id, 1));
    if (strip != FOCAL_LAYER_NONE) Focal_setLayerOpacity(strip, stripe ? 1.0f : 0.0f);
    if (!values_dimmed) return;
    const uint16_t value = Focal_Layer_index(Focal_childID(id, 2));
    if (value != FOCAL_LAYER_NONE) Focal_setLayerOpacity(value, opacity > 0.0f ? 1.0f : 0.0f);
}

static void group_edge(Clay_ElementId id, Clay_Color color, unsigned int height)
{
    CLAY(id, {
        .layout = {.sizing = {GROUP_GROW, GROUP_FIXED(height)}},
        .backgroundColor = color,
    }) {}
}

void Focal_GroupRow_openFace(const struct Focal_GroupStyle *style, Clay_Color color)
{
    group_edge(FOCAL_ID("hairline"), style->hairline, 1);
    Clay__OpenElementWithId(FOCAL_ID("face"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {GROUP_GROW, GROUP_GROW}},
        .backgroundColor = color,
    });
}

void Focal_GroupRow_closeFace(const struct Focal_GroupStyle *style)
{
    Clay__CloseElement();
    if (!style->flat) group_edge(FOCAL_ID("shadow"), style->shadow, 2);
}

void Focal_GroupRow(struct Focal_GroupRowProps props)
{
    FOCAL_COMPONENT(GroupRow) {
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupStyle *style = props.style ? props.style : &theme->group;
    const int tall = props.detail != 0;
    const int swatch = props.swatch != 0;
    const unsigned int stripe = props.focused && !props.unstriped ? theme->focus_stripe_width : 0u;
    /* The face lies between the 1 px hairline and the 2 px shadow, so its
     * padding is the row's less those. */
    const Clay_Padding padding = {
        .left = (uint16_t)(style->padding_left - stripe),
        .right = swatch ? style->swatch_inset : props.opens ? 0 : style->padding_right,
        .top = tall ? style->tall_padding_top - 1u : swatch ? style->swatch_inset - 1u : 0,
        .bottom = tall ? style->tall_padding_bottom - 2u : swatch ? style->swatch_inset - 2u : 0,
    };
    const Clay_Color text = props.disabled ? theme->text_disabled : theme->text;
    const Clay_String name = group_text(props.title ? props.title : props.label);
    const Clay_String value = group_text(props.value);
    const Clay_String detail = group_text(props.detail);
    CLAY(FOCAL_ID("row"), {
        .layout = {
            .sizing = {GROUP_GROW, CLAY_SIZING_FIT(style->row_height)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
        },
        .backgroundColor = props.menu_row ? (Clay_Color){0} : style->group,
    }) {
        Focal_GroupRow_openFace(style, props.focused ? style->focus :
            props.menu_row ? style->group : (Clay_Color){0});
        {
            if (stripe) {
                CLAY(FOCAL_ID("stripe"), {
                    .layout = {.sizing = {GROUP_FIXED(stripe), GROUP_GROW}},
                    .backgroundColor = Focal_Theme_accent(theme, props.accent),
                    .floating = {.attachTo = props.menu_row ? CLAY_ATTACH_TO_PARENT : 0},
                }) {}
            }
            if (props.menu_row) {
                grouped_menu_item(&props, style, theme);
            } else CLAY(FOCAL_ID("content"), {
                .layout = {
                    .sizing = {GROUP_GROW, GROUP_GROW},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .padding = padding,
                    .childGap = style->detail_gap,
                    .childAlignment = {.y = tall ? CLAY_ALIGN_Y_TOP : CLAY_ALIGN_Y_CENTER},
                },
            }) {
                CLAY(FOCAL_ID("line"), {
                    .layout = {
                        .sizing = {GROUP_GROW, CLAY_SIZING_FIT(0)},
                        .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                    },
                }) {
                    if (props.checked) {
                        FOCAL_CHECKMARK(.text_size = style->label_size, .accent = props.accent);
                        CLAY(FOCAL_ID("check-gap"), {
                            .layout = {.sizing = {GROUP_FIXED(style->line_gap), GROUP_FIXED(1)}}}) {}
                    }
                    if (name.length) CLAY_TEXT(name, CLAY_TEXT_CONFIG({
                        .fontSize = props.title ? style->title_size : style->label_size,
                        .textColor = text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    CLAY(FOCAL_ID("space"), {.layout = {.sizing = {GROUP_GROW, CLAY_SIZING_FIT(0)}}}) {}
                    for (unsigned int i = 0; i < 2u; ++i) {
                        if (!props.icons[i]) continue;
                        CLAY(FOCAL_IDI("icon", i), {
                            .layout = {.sizing = {GROUP_FIXED(style->label_size),
                                                  GROUP_FIXED(style->label_size)}},
                            .backgroundColor = text,
                            .image = {.imageData = (void *)(uintptr_t)props.icons[i]},
                        }) {}
                        CLAY(FOCAL_IDI("icon-gap", i), {
                            .layout = {.sizing = {GROUP_FIXED(style->line_gap), GROUP_FIXED(1)}}}) {}
                    }
                    if (value.length) CLAY_TEXT(value, CLAY_TEXT_CONFIG({
                        .fontSize = style->label_size,
                        .textColor = theme->value_ink.a && !props.focused && !props.disabled ? theme->value_ink : text,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    if (swatch) group_swatch(style, *props.swatch);
                    if (props.opens) group_disclosure(style, props.disclosure.a ? props.disclosure :
                                                     theme->disclosure, props.disabled);
                }
                if (detail.length) CLAY_TEXT(detail, CLAY_TEXT_CONFIG({
                    .fontSize = style->detail_size, .lineHeight = style->detail_line_height,
                    .textColor = props.warning ? theme->error_text :
                                 props.disabled ? style->dim : style->secondary,
                    .wrapMode = CLAY_TEXT_WRAP_WORDS}));
            }
        }
        Focal_GroupRow_closeFace(style);
    }
    }
}

void Focal_Section(struct Focal_SectionProps props)
{
    FOCAL_COMPONENT(Section) {
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupStyle *style = props.style ? props.style : &theme->group;
    const Clay_String title = group_text(props.title);
    CLAY(FOCAL_ID("section"), {
        .layout = {
            .sizing = {GROUP_GROW, CLAY_SIZING_FIT(0)},
            .padding = {style->section_padding_left, style->margin,
                        style->section_padding_top, style->section_padding_bottom},
        },
    }) {
        if (title.length) CLAY_TEXT(title, CLAY_TEXT_CONFIG({
            .fontSize = style->section_size, .textColor = props.color.a ? props.color : theme->text,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
    }
}

#if FOCAL_PREVIEWS
#include "focal_preview.h"
#include "focal_theme_assets.h"

FOCAL_PREVIEW("Grouped rows",
               .description = "A section heading over a card of rows, with a value, a swatch, and a row that opens another screen.") {
    (void)props;
    static const Clay_Color red = {232, 74, 62, 255};
    const struct Focal_Theme *theme = &Focal_Theme_x100vi;
    FOCAL_THEME(theme) {
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = {0, 0, 20, 0}},
            .backgroundColor = theme->background,
        }) {
            FOCAL_SECTION("appearance", .title = "Appearance");
            FOCAL_GROUP("colors") {
                FOCAL_GROUP_ROW("rec", .label = "REC COLOR", .swatch = &red);
                FOCAL_GROUP_ROW("quality", .label = "IMAGE QUALITY", .value = "FINE");
                FOCAL_GROUP_ROW("size", .label = "IMAGE SIZE", .value = "L 3:2", .opens = 1);
            }
        }
    }
}
#endif
