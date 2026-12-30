/* BACKGROUND COLOR's editor: a bar two rows high, GRAY and the hues on the
 * first row and BLACK and the muted hues on the second. Column 0 holds GRAY
 * and BLACK. The options' keys run GRAY, BLACK, the hues, the muted hues. */
#include "setup_page_parts.h"

#define HueBar_HUES FUJIMOD_SETUP_APPEARANCE_HUES
#define HueBar_COLUMNS (1 + HueBar_HUES)
#define HueBar_NEUTRALS 2u

static uint32_t HueBar_key(int row, int column)
{
    if (!column) return (uint32_t)row;
    return HueBar_NEUTRALS + (uint32_t)(row * HueBar_HUES + column - 1);
}

static int HueBar_row(uint32_t key)
{
    return key < HueBar_NEUTRALS ? (int)key : (int)((key - HueBar_NEUTRALS) / HueBar_HUES);
}

static int HueBar_column(uint32_t key)
{
    return key < HueBar_NEUTRALS ? 0 : (int)((key - HueBar_NEUTRALS) % HueBar_HUES) + 1;
}

/* The grid lays out in its own pass, and again only when the cursor moves. */
struct HueBar_Grid {
    FM_ActionId action;
    uint32_t scope;
    uint32_t cursor;
};

static void HueBar_choice(struct HueBar_Grid grid, uint32_t key, Clay_Sizing sizing)
{
    CLAY(FM_SetupPage_choiceID(grid.scope, key), {
        .layout = {.sizing = sizing},
        .backgroundColor = FM_SetupPage_choiceColor(grid.action, key),
        .border = FM_SetupPage_choiceBorder(key == grid.cursor),
        .interactive = true}) {}
}

static void HueBar_grid(struct HueBar_Grid grid)
{
    const Clay_Sizing neutral = {CLAY_SIZING_FIXED(44), CLAY_SIZING_FIXED(28)};
    const Clay_Sizing hue = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)};
    CLAY(FOCAL_ID("hue-bar"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childGap = 14, .padding = {20, 20, 0, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        CLAY(FOCAL_ID("neutrals"), {
            .layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 6},
        }) {
            HueBar_choice(grid, HueBar_key(0, 0), neutral);
            HueBar_choice(grid, HueBar_key(1, 0), neutral);
        }
        CLAY(FOCAL_ID("hues"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 6},
        }) {
            for (int row = 0; row < 2; ++row) FOCAL_KEYED((unsigned int)row) {
                CLAY(FOCAL_ID("hue-row"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28)},
                               .childGap = 2},
                }) {
                    for (int column = 1; column < HueBar_COLUMNS; ++column)
                        HueBar_choice(grid, HueBar_key(row, column), hue);
                }
            }
        }
    }
}
FOCAL_MEMOIZABLE(HueBar_grid, struct HueBar_Grid)

static void HueBar_cells(FM_ActionId action, uint32_t scope, uint32_t cursor, uint32_t current)
{
    const struct HueBar_Grid grid = {action, scope, cursor};
    (void)current;
    FOCAL_LAYER_MEMO(FOCAL_ID("hue-grid"), HueBar_grid, &grid,
                     .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
}

static uint32_t HueBar_move(uint32_t cursor, int columns, int rows)
{
    int row = HueBar_row(cursor) + rows;
    int column = HueBar_column(cursor) + columns;
    if (row < 0) row = 0;
    if (row > 1) row = 1;
    if (column < 0) column = 0;
    if (column >= HueBar_COLUMNS) column = HueBar_COLUMNS - 1;
    return HueBar_key(row, column);
}

static void HueBar(const struct FM_MenuView *view)
{
    SetupColorEditor((struct SetupColorEditorProps){
        .action = view->node->action, .draw = HueBar_cells, .move = HueBar_move,
        .size = {0.0f, 90.0f}, .count = HueBar_NEUTRALS + FUJIMOD_SETUP_APPEARANCE_TINTS});
}
FM_MENU_VIEW(HueBar);
