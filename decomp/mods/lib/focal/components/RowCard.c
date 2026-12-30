#include "RowCard.h"
#include "ChangedDot.h"
#include "components_internal.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "x70_icons.h"
#include <string.h>

static int named(const struct Focal_RowCardProps *props)
{
    return props->name && props->name[0];
}

static float well_height(const struct Focal_RowCardProps *props)
{
    const struct Focal_RowCardStyle *style = &Focal_theme()->row_card;
    return named(props) && props->height > style->named_well_height ?
        style->named_well_height : props->height;
}

/* LEFT and RIGHT: a chevron at each end of `height` pixels from `top`, `inset`
 * from the sides, shown while focused and dim where the value stops. */
static void chevrons(const struct Focal_RowCardProps *props, float top, float height,
                     float left_inset, float right_inset)
{
    const struct Focal_RowCardStyle *style = &Focal_theme()->row_card;
    for (unsigned int side = 0; side < 2u; ++side) {
        Clay_Color ink = Focal_theme()->text;
        if (side ? props->at_end : props->at_start) ink.a *= 0.25f;
        CLAY(FOCAL_IDI("row chevron", side), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->chevron_size),
                                  CLAY_SIZING_FIXED(height)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .attachPoints = {
                    .element = side ? CLAY_ATTACH_POINT_RIGHT_TOP : CLAY_ATTACH_POINT_LEFT_TOP,
                    .parent = side ? CLAY_ATTACH_POINT_RIGHT_TOP : CLAY_ATTACH_POINT_LEFT_TOP},
                .offset = {.x = side ? -right_inset : left_inset, .y = top}},
        }) {
            FOCAL_VECTOR_ICON(.id = side ? X70_ICON_CHEVRON_RIGHT : X70_ICON_CHEVRON_LEFT,
                .width = style->chevron_size, .height = style->chevron_size, .color = ink);
        }
    }
}

static void title_line(const struct Focal_RowCardProps *props)
{
    const struct Focal_RowCardStyle *style = &Focal_theme()->row_card;
    if (props->focused)
        chevrons(props, style->name_top, style->named_header_height,
                 style->title_chevron_inset, style->title_chevron_inset);
    const size_t length = strlen(props->name);
    char *name = Focal_layoutText((unsigned int)length + 1u);
    Clay_Color ink = Focal_theme()->text;
    if (!props->focused) ink.a *= 0.7f;
    CLAY(FOCAL_ID("row name"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(style->named_header_height)},
                   .childGap = style->name_gap,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {.x = style->name_left, .y = style->name_top}},
    }) {
        if (name) {
            memcpy(name, props->name, length + 1u);
            Focal_Material_textCase(Focal_theme()->material, name);
            CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = name}),
                CLAY_TEXT_CONFIG({.fontSize = style->name_size, .textColor = ink,
                                  .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        if (props->changed) FOCAL_CHANGED_DOT(.size = 8);
    }
    if (props->trailing) CLAY(FOCAL_ID("row trailing"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(style->named_header_height)},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP,
                             .parent = CLAY_ATTACH_POINT_RIGHT_TOP},
            .offset = {.x = -(float)style->trailing_right, .y = style->trailing_top}},
    }) {
        props->trailing(props->trailing_context);
    }
}

float Focal_RowCard_open(const struct Focal_RowCardProps *props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_RowCardStyle *style = &theme->row_card;
    const struct Focal_Material card = Focal_Material_surface(theme->material,
        props->focused ? FOCAL_SURFACE_FOCUS : FOCAL_SURFACE_TRACK);
    const struct Focal_Material well = Focal_Material_surface(theme->material,
                                                              FOCAL_SURFACE_WELL);
    const Clay_CornerRadius radius = Focal_Material_corners(theme->material, style->radius);
    const float height = well_height(props);
    Clay__OpenElementWithId(FOCAL_ID("row card"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIXED(props->width), CLAY_SIZING_FIXED(props->height)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        FOCAL_MATERIAL_FILL(card),
        .cornerRadius = radius,
        .clip = {.horizontal = true, .vertical = true},
    });
    /* Under the well: the track shows only around a named row's well. */
    Focal_Material_lines(card, radius.topLeft);
    if (named(props)) {
        CLAY(FOCAL_ID("row title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(props->height - height)}},
        }) { title_line(props); }
    }
    const Clay_CornerRadius corners = named(props) ?
        (Clay_CornerRadius){.bottomLeft = radius.bottomLeft, .bottomRight = radius.bottomRight} :
        radius;
    Clay__OpenElementWithId(FOCAL_ID("row well"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}},
        FOCAL_MATERIAL_FILL(well), .border = well.edge,
        .cornerRadius = corners,
        .clip = {.horizontal = true, .vertical = true},
    });
    Focal_Material_lines(well, corners.bottomLeft);
    return height;
}

void Focal_RowCard_close(const struct Focal_RowCardProps *props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_RowCardStyle *style = &theme->row_card;
    const float dot = props->changed && !named(props) ? 7.0f : 0.0f;
    if (props->focused && !named(props))
        chevrons(props, 0.0f, well_height(props), style->chevron_inset + dot,
                 style->chevron_inset);
    Clay__CloseElement(); /* the well */
    /* Over the well: the card's outline, focus's bright one when focused. */
    const struct Focal_Material card = Focal_Material_surface(theme->material,
        props->focused ? FOCAL_SURFACE_FOCUS : FOCAL_SURFACE_TRACK);
    CLAY(FOCAL_ID("row outline"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(props->width), CLAY_SIZING_FIXED(props->height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
        .cornerRadius = Focal_Material_corners(theme->material, style->radius),
        .border = card.edge,
    }) {}
    if (props->changed && !named(props)) CLAY(FOCAL_ID("row changed"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(6), CLAY_SIZING_FIXED(6)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                             .parent = CLAY_ATTACH_POINT_LEFT_CENTER},
            .offset = {.x = 3}},
    }) { FOCAL_CHANGED_DOT(.size = 6); }
    Clay__CloseElement(); /* the card */
}
