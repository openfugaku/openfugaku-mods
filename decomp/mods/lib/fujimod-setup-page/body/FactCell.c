/* One fact about the build: its name, small and tracked, above its value.
 * A fact that is a page is a row that opens it. */
#include "setup_page_parts.h"

#define NAME_SIZE 16u
#define NAME_TRACKING 1u
#define VALUE_SIZE 26u
#define GAP 1u
#define PADDING_TOP 10u
#define PADDING_BOTTOM 11u

/* `ink` is the focused row's (the theme's focus_ink), or alpha 0 for the
 * cell's own colors. */
static void FactCell_text(const struct FM_MenuView *view, Clay_Color ink)
{
    const Clay_String name = FM_SetupPage_copy(view->node->label.utf8);
    CLAY(FOCAL_ID("text"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = GAP},
    }) {
        CLAY_TEXT(name, CLAY_TEXT_CONFIG({.fontSize = NAME_SIZE,
                                          .letterSpacing = NAME_TRACKING,
                                          .textColor = ink.a ? ink : Focal_theme()->group.secondary,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
        FM_SetupPage_text(view->node->value.utf8, VALUE_SIZE, ink.a ? ink : SETUP_WHITE);
    }
}

static void FactCell(const struct FM_MenuView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupStyle *style = &theme->group;
    const unsigned int stripe = view->focused ? theme->focus_stripe_width : 0u;
    const Clay_Color ink = view->focused ? theme->focus_ink : (Clay_Color){0};
    if (view->node->kind != FM_MenuKind_PAGE) {
        CLAY(FOCAL_ID("fact"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {style->padding_left, style->padding_right,
                                   PADDING_TOP, PADDING_BOTTOM}},
        }) { FactCell_text(view, (Clay_Color){0}); }
        return;
    }
    CLAY(FOCAL_ID("face"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
        .backgroundColor = view->focused ? style->focus : style->group,
    }) {
        if (stripe) CLAY(FOCAL_ID("stripe"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(stripe), CLAY_SIZING_GROW(0)}},
            .backgroundColor = Focal_Theme_accent(theme, SETUP_ACCENT),
        }) {}
        CLAY(FOCAL_ID("content"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {(uint16_t)(style->padding_left - stripe), 0,
                                   PADDING_TOP, PADDING_BOTTOM},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            FactCell_text(view, ink);
            Focal_GroupDisclosure(ink);
        }
    }
}
FM_MENU_VIEW(FactCell);
