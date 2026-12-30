/* A tintable vector and its atlas-cached blurred silhouette. */
#include "VectorIcon.h"
#include "components_internal.h"
#include "x70_vectors.h"
#include <stdint.h>

void Focal_VectorIcon(struct Focal_VectorIconProps props)
{
    if (!props.id || !props.width || !props.height) return;
    FOCAL_COMPONENT(VectorIcon) {
        FOCAL_KEYED(props.id) {
            const unsigned int shadow_source = props.shadow_source ? props.shadow_source :
                props.outline ? props.outline : props.id;
            const int z_index = props.z_index ? props.z_index : FOCAL_ICON_SHADOW_Z;
            unsigned int blurred = props.shadow && props.shadow->color.a > 0 ?
                x70_vectors_shadow_id(shadow_source, props.shadow->radius) : 0;
            unsigned int pad = x70_vectors_shadow_padding(blurred);
            CLAY(FOCAL_ID("icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIXED(props.height)}},
            }) {
                if (blurred) {
                    CLAY(FOCAL_ID("shadow"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(props.width + 2u * pad),
                                               CLAY_SIZING_FIXED(props.height + 2u * pad)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                            .zIndex = z_index,
                            .offset = {.x = -(float)pad, .y = (float)props.shadow->offset_y - (float)pad}},
                        .image = {.imageData = (void *)(uintptr_t)blurred},
                        .backgroundColor = props.shadow->color,
                    }) {}
                }
                if (props.outline) {
                    CLAY(FOCAL_ID("outline"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIXED(props.height)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z_index + 1},
                        .image = {.imageData = (void *)(uintptr_t)props.outline},
                        .backgroundColor = props.outline_color,
                    }) {}
                }
                CLAY(FOCAL_ID("foreground"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIXED(props.height)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z_index + 2},
                    .image = {.imageData = (void *)(uintptr_t)props.id},
                    .backgroundColor = props.color,
                    .userData = (void *)(uintptr_t)props.paint_set,
                }) {}
            }
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Connection status artwork",
              .description = "The Wi-Fi and lock vectors use different sizes and tints to distinguish connection status from network protection.", .height = 130) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("network status", 80, .childGap = 16) {
            FOCAL_VECTOR_ICON(.id = X70_ICON_WIFI, .width = 60, .height = 60,
                              .color = Focal_theme()->text);
            SDK_PREVIEW_LABEL("Studio Wi-Fi");
            FOCAL_VECTOR_ICON(.id = X70_ICON_LOCK, .width = 34, .height = 34,
                              .color = Focal_Theme_accent(Focal_theme(), FOCAL_ACCENT_BLUE));
        }
    }
}
#endif
