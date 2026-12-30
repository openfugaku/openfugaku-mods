/* REC, SET-UP and PLAY COLOR's editor: the swatches four to a row, with a
 * check on the current one. */
#include "setup_page_parts.h"

#include "Checkmark.h"

#define SwatchGrid_COLUMNS 4u
#define SwatchGrid_ROWS (FUJIMOD_SETUP_APPEARANCE_SWATCHES / SwatchGrid_COLUMNS)

static void SwatchGrid_cells(FM_ActionId action, uint32_t scope, uint32_t cursor,
                             uint32_t current)
{
    /* The swatches are the picker's own cells: as tall as a menu row and as
     * wide as one quarter of the picker area, four to a row and three rows.
     */
    const struct Focal_Theme *theme = Focal_theme();
    const float pitch = Focal_Row_height(theme, Focal_screenSize().height);
    CLAY(FOCAL_ID("grid"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 10,
                   .padding = CLAY_PADDING_ALL(13)},
    }) {
        for (uint32_t row = 0; row < SwatchGrid_ROWS; ++row) FOCAL_KEYED(row) {
            CLAY(FOCAL_ID("line"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .childGap = 10},
            }) {
                for (uint32_t column = 0; column < SwatchGrid_COLUMNS; ++column) {
                    const uint32_t key = row * SwatchGrid_COLUMNS + column;
                    CLAY(FM_SetupPage_choiceID(scope, key), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(pitch)},
                                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
                        .backgroundColor = FM_SetupPage_choiceColor(action, key),
                        .border = FM_SetupPage_choiceBorder(key == cursor),
                        .interactive = true}) {
                        /* The last swatch is white: its check takes the accent. */
                        if (key == current)
                            FOCAL_CHECKMARK(.text_size = 24,
                                            .tone = key + 1u == FUJIMOD_SETUP_APPEARANCE_SWATCHES ?
                                                    FOCAL_CHECKMARK_ACCENT : FOCAL_CHECKMARK_CONTRAST,
                                            .accent = SETUP_ACCENT);
                    }
                }
            }
        }
    }
}

/* LEFT and RIGHT run on from one row to the next; every move stops at the
 * first and the last swatch. */
static uint32_t SwatchGrid_move(uint32_t cursor, int columns, int rows)
{
    int next = (int)cursor + columns + rows * (int)SwatchGrid_COLUMNS;
    if (next < 0) next = 0;
    if (next >= FUJIMOD_SETUP_APPEARANCE_SWATCHES) next = FUJIMOD_SETUP_APPEARANCE_SWATCHES - 1;
    return (uint32_t)next;
}

static void SwatchGrid(const struct FM_MenuView *view)
{
    const float pitch = Focal_Row_height(Focal_theme(), Focal_screenSize().height);
    SetupColorEditor((struct SetupColorEditorProps){
        .action = view->node->action, .draw = SwatchGrid_cells, .move = SwatchGrid_move,
        .size = {0.0f, 3.0f * pitch + 2.0f * 10.0f + 2.0f * 13.0f},
        .count = FUJIMOD_SETUP_APPEARANCE_SWATCHES});
}
FM_MENU_VIEW(SwatchGrid);
