#include "ScrollArrow.h"
#include "components_internal.h"
#include "focal_gesture.h"
#include "VectorIcon.h"

struct scroll_arrow_state {
    struct Focal_ScrollArrowDelegate delegate;
    void *context;
    int down;
};

static int selected(void *context, const struct Focal_Gesture *gesture)
{
    struct scroll_arrow_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && state->delegate.selected)
        state->delegate.selected(state->context, state->down);
    return 1;
}

static void scroll_arrow(Clay_ElementId row_id, Clay_ElementId image_id,
                         const struct Focal_Theme *theme,
                         struct Focal_ResolvedAsset asset, int visible)
{
    CLAY(FOCAL_ID("row"), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0),
                       CLAY_SIZING_FIXED(theme->list_edge_padding)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .childAlignment = {
                .x = CLAY_ALIGN_X_CENTER,
                .y = CLAY_ALIGN_Y_CENTER,
            },
        },
    }) {
        if (visible) {
            /* Owned icons take the page's title ink, as the back chevron
             * does; stock vectors keep their own painted colours. */
            if (asset.kind == FOCAL_ASSET_KIND_VECTOR && (asset.id >> 24) != 0xffu) {
                CLAY(image_id, {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIXED(theme->scroll_arrow_width),
                                   CLAY_SIZING_FIXED(theme->list_edge_padding)},
                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                           .y = CLAY_ALIGN_Y_CENTER},
                    },
                }) {
                    FOCAL_VECTOR_ICON(.id = asset.id,
                                      .width = theme->list_edge_padding,
                                      .height = theme->list_edge_padding,
                                      .color = theme->title_text);
                }
            } else {
                CLAY(image_id, {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIXED(theme->scroll_arrow_width),
                                   CLAY_SIZING_FIXED(theme->list_edge_padding)},
                    },
                    .image = {.imageData = (void *)(uintptr_t)asset.id},
                }) {}
            }
            FOCAL_LAYER(row_id,
                .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE),
                                      CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = FOCAL_POPUP_ARROWS_Z,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                     .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
                .interactive = true,
            ) {}
        }
    }
}

void Focal_ScrollArrow(struct Focal_ScrollArrowProps props)
{
    FOCAL_COMPONENT(ScrollArrow) {
        FOCAL_KEYED(props.down ? 1u : 0u) {
            const struct Focal_Theme *theme = Focal_theme();
            struct Focal_ResolvedAsset asset = {0};
            enum Focal_AssetRole role = props.down ? FOCAL_ASSET_SCROLL_DOWN :
                FOCAL_ASSET_SCROLL_UP;
            if (Focal__resolveAsset(theme, role, &asset)) {
                if (props.visible && props.delegate && props.delegate->selected &&
                    Focal_hasContext()) {
                    struct scroll_arrow_state *state =
                        FOCAL_STATE(struct scroll_arrow_state);
                    if (state) {
                        state->delegate = *props.delegate;
                        state->context = props.context;
                        state->down = !!props.down;
                        (void)Focal_Gesture_attach(FOCAL_ID("hit").id,
                            FOCAL_GESTURE_TAP, 0, selected, state);
                    }
                }
                scroll_arrow(FOCAL_ID("hit"), FOCAL_ID("image"), theme,
                             asset, props.visible);
            }
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Scroll through a menu",
              .description = "Up and down arrows frame a list with more settings beyond both edges.", .height = 240) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        FOCAL_SCROLL_ARROW(.visible = 1);
        FOCAL_GROUP("settings") {
            FOCAL_GROUP_ROW("quality", .label = "IMAGE QUALITY", .value = "FINE");
            FOCAL_GROUP_ROW("size", .label = "IMAGE SIZE", .value = "L 3:2");
        }
        FOCAL_SCROLL_ARROW(.down = 1, .visible = 1);
    }
}
#endif
