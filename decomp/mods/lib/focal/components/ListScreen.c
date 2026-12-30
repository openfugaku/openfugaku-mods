#include "ListScreen.h"
#include "components_internal.h"

/* An editor's list: the edge bands with their scroll arrows around the row
 * stack and a focus bar beneath row focus_row. */
void Focal_ListScreen(struct Focal_ListScreenProps props)
{
    FOCAL_COMPONENT(ListScreen) {
    const struct Focal_ListPage *page = props.page;
    if (!page) return;
    const struct Focal_Theme *theme = Focal_theme();
    Clay_Dimensions viewport = Clay_GetLayoutDimensions();
    float row_height = Focal_Row_height(theme, viewport.height);
    int arrows_enabled = props.arrows &&
        page->focus_scope == FOCAL_FOCUS_SCOPE_ROWS;
    unsigned int i, count = page->row_count < FOCAL_LIST_ROWS ? page->row_count : FOCAL_LIST_ROWS;
    CLAY(FOCAL_ID("list"), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
        },
    }) {
        FOCAL_SCROLL_ARROW(
            .visible = arrows_enabled && page->more_above,
            .delegate = props.arrow_delegate, .context = props.context,
        );
        CLAY(FOCAL_ID("rows"), {
            .layout = {
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
            },
        }) {
            for (i = 0; i < count; ++i) FOCAL_KEYED(i) {
                /* The focus bar is the cell's background, so it paints
                 * beneath that row and its separator. A floating bar with a
                 * negative zIndex would not work: Clay positions floating
                 * roots in zIndex order, so one below its parent's root is
                 * placed before its parent has a position and lands at the
                 * layout origin, under any title above the list. */
                const Clay_ElementId id = FOCAL_ID("cell");
                const Clay_ElementDeclaration cell = {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(row_height)}},
                    .backgroundColor = props.focus_bar && i == props.focus_row ?
                        theme->focus_bar : (Clay_Color){0},
                };
                if (props.separate_row_paint) {
                    FOCAL_LAYER(id, .layout = cell.layout, .backgroundColor = cell.backgroundColor) {
                        FOCAL_LIST_ITEM(.row = &page->rows[i], .clip_label = props.clip_label);
                    }
                } else {
                    CLAY(id, cell) {
                        FOCAL_LIST_ITEM(.row = &page->rows[i], .clip_label = props.clip_label);
                    }
                }
            }
        }
        FOCAL_SCROLL_ARROW(
            .down = 1, .visible = arrows_enabled && page->more_below,
            .delegate = props.arrow_delegate, .context = props.context,
        );
    }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Image quality settings list",
              .description = "The list highlights its leading row and shows a down arrow when more settings are available.", .height = 395) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_ListPage page = {
            .row_count = 4, .more_below = 1,
            .rows = {
                {.label = {.utf8 = "IMAGE SIZE"}, .value = {.utf8 = "L 3:2"}, .opens = 1},
                {.label = {.utf8 = "IMAGE QUALITY"}, .value = {.utf8 = "FINE"}},
                {.label = {.utf8 = "RAW RECORDING"}, .value = {.utf8 = "LOSSLESS"}},
                {.label = {.utf8 = "FILM SIMULATION"}, .value = {.utf8 = "PROVIA"}},
            },
        };
        FOCAL_TITLE_BAR(.title = {.utf8 = "IMAGE QUALITY SETTING"});
        FOCAL_LIST_SCREEN(.page = &page, .focus_bar = 1, .arrows = 1);
    }
}
#endif
