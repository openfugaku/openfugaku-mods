#include "BackButton.h"
#include "components_internal.h"
#include "x70_icons.h"

static void chevron(int16_t z_index)
{
    FOCAL_COMPONENT(BackButtonChevron) {
        const struct Focal_Theme *theme = Focal_theme();
        FOCAL_VECTOR_ICON(.id = X70_ICON_POINTER,
                          .width = theme->title_back_size,
                          .height = theme->title_back_size,
                          .color = theme->title_text,
                          .shadow = &theme->title_back_shadow,
                          .z_index = z_index);
    }
}

static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct Focal_BackButtonProps *back = context;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) back->on_back(back->context);
    return 1;
}

/* The ‹ back button at a page title band's start. */
void Focal_BackButton(struct Focal_BackButtonProps props)
{
    FOCAL_COMPONENT(BackButton) {
        const struct Focal_Theme *theme = Focal_theme();
        const Clay_ElementId button = FOCAL_ID("button");
        if (props.on_back && Focal_hasContext()) {
            struct Focal_BackButtonProps *back = FOCAL_STATE(struct Focal_BackButtonProps);
            if (back) {
                *back = props;
                Focal_Gesture_attach(button.id, FOCAL_GESTURE_TAP, 0, tapped, back);
            }
        }
        /* The touch target overlays the title band's start; the ‹ centers in the band. */
        CLAY(button, {
            .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE),
                                  CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE)},
                       .padding = {theme->popup_window_back_gap, 0,
                                   (uint16_t)((theme->title_height - theme->title_back_size) / 2u), 0}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = props.z_index},
            .interactive = true,
        }) {
            CLAY(FOCAL_ID("icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->title_back_size),
                                      CLAY_SIZING_FIXED(theme->title_back_size)}},
            }) { chevron(props.z_index); }
        }
    }
}

void Focal_BackButton_chevron(void)
{
    chevron(FOCAL_ICON_SHADOW_Z);
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Back from display settings",
              .description = "The back button sits at the leading edge of a hosted settings title.", .height = 100) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("title", Focal_theme()->title_height, .childAlignment.x = CLAY_ALIGN_X_CENTER) {
            FOCAL_BACK_BUTTON();
            SDK_PREVIEW_LABEL("DISPLAY SETTING");
        }
    }
}
#endif
