#include "FocusBar.h"
#include "components_internal.h"

void Focal_FocusBar(struct Focal_FocusBarProps props)
{
    FOCAL_COMPONENT(FocusBar) {
        const struct Focal_Theme *theme = Focal_theme();
        Clay_Color bar = theme->focus_bar;
        if (!props.focused) {
            const float opacity = props.rail_focused ? theme->rail_rows_opacity :
                theme->focus_unfocused_opacity;
            bar.a = (unsigned char)((float)bar.a * opacity);
        }
        CLAY(FOCAL_ID("bar"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .backgroundColor = bar,
        }) {
            if (props.stripe && props.focused) {
                CLAY(FOCAL_ID("stripe"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(theme->focus_stripe_width),
                                          CLAY_SIZING_GROW(0)}},
                    .backgroundColor = Focal_Theme_accent(theme, props.accent),
                }) {}
            }
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Active and inactive row focus",
              .description = "The active row carries an accent stripe while the inactive focus highlight uses a muted fill.", .height = 180) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("focused", 60) {
            FOCAL_FOCUS_BAR(.focused = 1, .stripe = 1, .accent = FOCAL_ACCENT_RED);
            CLAY(FOCAL_ID("focused label"), {
                .layout = {.padding = {20, 20, 0, 0},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                              .parent = CLAY_ATTACH_POINT_LEFT_CENTER}},
            }) { SDK_PREVIEW_LABEL("IMAGE QUALITY"); }
        }
        SDK_PREVIEW_ROW("inactive focus", 60) {
            FOCAL_FOCUS_BAR();
            CLAY(FOCAL_ID("inactive label"), {
                .layout = {.padding = {20, 20, 0, 0}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                              .parent = CLAY_ATTACH_POINT_LEFT_CENTER}},
            }) { SDK_PREVIEW_LABEL("FILM SIMULATION"); }
        }
    }
}
#endif
