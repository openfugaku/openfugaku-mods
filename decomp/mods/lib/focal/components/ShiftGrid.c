/* Stock grid artwork and a GL cursor over live view. */
#include "ShiftGrid.h"
#include "components_internal.h"
#include "focal_ui.h"
#include <stdint.h>

int Focal_ShiftGrid_move(const struct Focal_ShiftGrid *grid, int values[2],
                          unsigned int direction)
{
    const int axis = direction == FOCAL_UP || direction == FOCAL_DOWN;
    int previous = values[axis];
    values[axis] += direction == FOCAL_UP || direction == FOCAL_RIGHT ? 1 : -1;
    if (values[axis] < grid->minimum) values[axis] = grid->minimum;
    if (values[axis] > grid->maximum) values[axis] = grid->maximum;
    return values[axis] != previous;
}

void Focal_ShiftGrid(struct Focal_ShiftGridProps props)
{
    const struct Focal_ShiftGridContent content = props.content;
    FOCAL_COMPONENT(ShiftGrid) {
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ShiftGridStyle *style = &theme->shift_grid;
    float divisions = (float)(content.maximum - content.minimum + 2);
    float x = (style->width - style->cursor_size) / 2.0f +
        content.values[0] * style->width / divisions;
    float y = (style->height - style->cursor_size) / 2.0f -
        content.values[1] * style->height / divisions;
    CLAY(FOCAL_ID("grid"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
    }) {
        FOCAL_POPUP_TITLE_BAR(.title = &content.title,
                              .artwork = &content.mode_artwork,
                              .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
        CLAY(FOCAL_ID("body"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {0, style->inset_right, style->inset_top, 0},
                       .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}},
        }) {
            CLAY(FOCAL_ID("panel"), {
                .layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM},
                .backgroundColor = style->background,
            }) {
                CLAY(FOCAL_ID("map"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(style->width),
                                          CLAY_SIZING_FIXED(style->height)}},
                    .image = {.imageData = (void *)(uintptr_t)content.artwork},
                }) {
                    CLAY(FOCAL_ID("cursor"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(style->cursor_size),
                                              CLAY_SIZING_FIXED(style->cursor_size)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {.x = x, .y = y}},
                        .border = {.color = style->cursor,
                                   .width = CLAY_BORDER_ALL(style->cursor_border)},
                    }) {}
                }
                CLAY(FOCAL_ID("caption"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->caption_height)},
                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    Clay_String caption = Focal_modelString(&content.caption);
                    CLAY_TEXT(Focal_text(caption.chars, (unsigned int)caption.length),
                              CLAY_TEXT_CONFIG({
                        .fontSize = style->text_size, .letterSpacing = style->tracking,
                        .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
        FOCAL_KEY_ACTION_ROW(
            .hints = &content.hint, .count = 1,
            .placement = FOCAL_KEY_ACTION_PICKER,
            .anchor = FOCAL_ID("grid").id,
            .delegate = props.delegate, .context = props.context,
        );
    }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Fine-tune white balance",
              .description = "The outlined cursor shows a white balance adjustment of two steps toward red and one toward blue.", .height = 450) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        FOCAL_SHIFT_GRID(.content = {
            .title = {.label = {.utf8 = "WHITE BALANCE SHIFT"}},
            .caption = {.utf8 = "R: +2   B: -1"},
            .hint = {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
            .artwork = SDK_PREVIEW_WB_GRID,
            .values = {2, -1}, .minimum = -9, .maximum = 9,
        });
    }
}
#endif
