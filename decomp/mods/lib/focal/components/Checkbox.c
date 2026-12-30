#include "Checkbox.h"
#include "components_internal.h"

void Focal_Checkbox(struct Focal_CheckboxProps props)
{
    FOCAL_COMPONENT(Checkbox) {
        const struct Focal_Theme *theme = Focal_theme();
        Clay_Color tint = Focal_Theme_accent(theme, props.accent);
        CLAY(FOCAL_ID("box"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->popup_checkbox_size),
                                  CLAY_SIZING_FIXED(theme->popup_checkbox_size)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = props.checked ? tint : (Clay_Color){0},
            .cornerRadius = CLAY_CORNER_RADIUS(6),
            .border = {.color = props.checked ? tint : theme->disclosure, .width = CLAY_BORDER_ALL(2)},
        }) {
            if (props.checked)
                FOCAL_CHECKMARK(.accent = props.accent,
                                .tone = FOCAL_CHECKMARK_CONTRAST);
        }
    }
}

#if FOCAL_PREVIEWS
#include "focal_preview.h"
#include "focal_theme_assets.h"

FOCAL_PREVIEW("Check boxes",
               .description = "Checked and empty boxes in the default palette.") {
    (void)props;
    const struct Focal_Theme *theme = &Focal_Theme_x100vi;
    FOCAL_THEME(theme) {
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 28,
                       .padding = {72, 72, 72, 72}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->background,
        }) {
            FOCAL_KEYED("checked blue") FOCAL_CHECKBOX(.checked = 1, .accent = FOCAL_ACCENT_BLUE);
            FOCAL_KEYED("empty blue") FOCAL_CHECKBOX(.checked = 0, .accent = FOCAL_ACCENT_BLUE);
            FOCAL_KEYED("checked red") FOCAL_CHECKBOX(.checked = 1, .accent = FOCAL_ACCENT_RED);
            FOCAL_KEYED("checked green") FOCAL_CHECKBOX(.checked = 1, .accent = FOCAL_ACCENT_GREEN);
        }
    }
}
#endif
