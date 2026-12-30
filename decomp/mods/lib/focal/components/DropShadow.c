/* A soft shadow under its content (DropShadow.h): an element that fits its
 * content and carries the shadow, which the layer layout draws before the
 * content. */
#include "DropShadow.h"

void Focal_DropShadow_open(struct Focal_LayerShadow shadow)
{
    Clay__OpenElementWithId(FOCAL_ID("drop-shadow"));
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
        .custom = {.customData = Focal_accessibility() & FOCAL_FORCED_COLORS ?
            0 : Focal_LayerLayout_shadow(&shadow)},
    });
}

void Focal_DropShadow_close(void)
{
    Clay__CloseElement();
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Raised settings card",
              .description = "A rounded settings card casts a soft shadow onto the surrounding panel.", .height = 190) {
    (void)props;
    FOCAL_THEME(&Focal_Theme_x100vi) {
        CLAY(FOCAL_ID("shadow stage"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = {52, 56, 63, 255},
        }) {
            FOCAL_DROP_SHADOW("card", .color = {0, 0, 0, 210}, .radius = 16, .offset_y = 8) {
                CLAY(FOCAL_ID("surface"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(360), CLAY_SIZING_FIXED(94)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                    .backgroundColor = {85, 90, 99, 255}, .cornerRadius = CLAY_CORNER_RADIUS(14),
                }) { SDK_PREVIEW_LABEL("IMAGE QUALITY"); }
            }
        }
    }
}
#endif
