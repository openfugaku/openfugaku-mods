#include "Grid.h"
#include "components_internal.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include "x70_glyphs.h"

struct grid_cell_state {
    struct Focal_GridDelegate delegate;
    void *context;
    unsigned int index;
};

static int grid_cell_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct grid_cell_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && state->delegate.tapped)
        state->delegate.tapped(state->context, state->index);
    return 1;
}

static int grid_cell_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct grid_cell_state *state = context;
    if (!state->delegate.panned) return gesture->phase != FOCAL_GESTURE_SHOULD_RECEIVE;
    return state->delegate.panned(state->context, state->index, gesture);
}

void Focal_Grid_glyph(struct Focal_GridGlyphProps props)
{
    if (!props.artwork || !props.size) return;
    FOCAL_COMPONENT(GridGlyph) {
        FOCAL_KEYED(props.index) {
            int left = 0;
            unsigned int ink_width = props.size;
            (void)FM_FocalRenderer_glyphBounds(props.artwork, props.size, &left, &ink_width);
            char *glyph = Focal_layoutText(5);
            Clay_String text = {.chars = glyph,
                .length = glyph ? (int32_t)x70_utf8_encode(glyph, props.artwork) : 0};
            CLAY(FOCAL_ID("icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(ink_width),
                                      CLAY_SIZING_FIXED(props.size)}},
            }) {
                CLAY(FOCAL_ID("glyph"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0),
                                          CLAY_SIZING_FIXED(props.size)}},
                    .floating = {.parentId = FOCAL_ID("icon").id,
                        .offset = {.x = -(float)left},
                        .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                         .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                        .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
                }) {
                    if (glyph) CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = props.size,
                        .textColor = props.color, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}

unsigned int Focal_Grid_coordinate(char *out, const struct Focal_Grid *grid,
                                   unsigned int index)
{
    char digits[3];
    unsigned int row = index / grid->columns + 1u, length = 0;
    do {
        digits[length++] = (char)('0' + row % 10u);
        row /= 10u;
    } while (row && length < sizeof digits);
    out[0] = (char)('A' + index % grid->columns);
    for (unsigned int i = 0; i < length; ++i) out[1 + i] = digits[length - 1u - i];
    out[1 + length] = 0;
    return length + 1u;
}

uint32_t Focal_Grid_member(uint32_t group, unsigned int index)
{
    return Focal_childID(group, index + 1u);
}

void Focal_Grid(struct Focal_GridProps props)
{
    FOCAL_COMPONENT(Grid) {
        if (!props.grid || !props.grid->columns) return;
        const unsigned int columns = props.grid->columns;
        CLAY(FOCAL_ID("tiles"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {props.grid->inset_left, 0,
                                   props.grid->inset_top, 0},
                       .childGap = props.grid->row_gap,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            for (unsigned int row = 0; row * columns < props.count; ++row) {
                CLAY(FOCAL_IDI("row", row), {
                    .layout = {.childGap = props.grid->column_gap},
                }) {
                    const unsigned int first = row * columns;
                    const unsigned int end = first + columns < props.count ?
                        first + columns : props.count;
                    for (unsigned int index = first; index < end; ++index) {
                        FOCAL_KEYED(index) {
                            struct grid_cell_state *cell = FOCAL_STATE(struct grid_cell_state);
                            if (cell) {
                                cell->delegate = props.delegate ? *props.delegate :
                                    (struct Focal_GridDelegate){0};
                                cell->context = props.input_context;
                                cell->index = index;
                                if (cell->delegate.tapped)
                                    (void)Focal_Gesture_attach(FOCAL_ID("tile").id,
                                        FOCAL_GESTURE_TAP, 0, grid_cell_tap, cell);
                                if (cell->delegate.panned)
                                    (void)Focal_Gesture_attach(FOCAL_ID("tile").id,
                                        FOCAL_GESTURE_PAN, 0, grid_cell_pan, cell);
                            }
                            if (props.focus_group) {
                                const uint32_t member = Focal_Grid_member(props.focus_group, index);
                                CLAY(((Clay_ElementId){.id = member}), {
                                    .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                                    .focusable = !props.focusable ||
                                        props.focusable(props.context, index),
                                }) {
                                    if (props.tile)
                                        props.tile(props.context, index, member == props.focused_member);
                                }
                            } else if (props.tile)
                                props.tile(props.context, index, index == props.focused);
                        }
                    }
                }
            }
        }
    }
}

void Focal_GridTile(struct Focal_GridTileProps props)
{
    if (!props.grid) return;
    const struct Focal_Grid *grid = props.grid;
    const unsigned int index = props.index;
    const unsigned int artwork = props.artwork;
    const int focused = props.focused;
    const struct Focal_Theme *theme = Focal_theme();
    const float width = grid->tile_width;
    const float height = grid->tile_height;
    const unsigned int size = grid->icon_size;
    /* A live tile's top edge catches the light a fixed step above its face,
     * focused or not, so the focused tile stays raised; a flat look has none. */
    const float opacity = 255 * theme->q_tile_opacity;
    Clay_Color face = focused ? theme->q_tile_focus : theme->q_tile_face, light = {255, 255, 255, opacity};
    if (focused && props.light_focus) face = (Clay_Color){218, 218, 222, opacity};
    else if (!face.a) face = focused ? (Clay_Color){104, 104, 108, opacity} : (Clay_Color){54, 54, 58, opacity};
    face.a = opacity;
    if (!props.light_focus) light = (Clay_Color){face.r + 64, face.g + 64, face.b + 66, opacity};
    Clay_Color edge = theme->q_tile_edge;
    edge.a = opacity;
    CLAY(FOCAL_ID("tile"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(width), CLAY_SIZING_FIXED(height)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = grid->live ? face :
                focused ? theme->focus_bar : theme->popup_background,
            .border = {.color = grid->live ? edge : theme->popup_border,
                .width = CLAY_BORDER_ALL(grid->live || !focused ? 1 : 0)},
            .interactive = true,
    }) {
            if (grid->live && !theme->q_tile_flat) {
                CLAY(FOCAL_ID("top-light"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(width - 2.0f),
                                          CLAY_SIZING_FIXED(1)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {1, 1}},
                    .backgroundColor = light,
                }) {}
            }
            if (grid->content) grid->content(index, grid->context);
            else if (artwork > Focal__glyphLast(theme)) {
                CLAY(FOCAL_ID("vector"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
                    .image = {.imageData = (void *)(uintptr_t)artwork},
                }) {}
            } else if (artwork) {
                FOCAL_KEYED(index) {
                    FOCAL_GRID_GLYPH(.index = index, .artwork = artwork,
                                     .size = size, .color = theme->text);
                }
            }
            char *code = grid->coordinates ? Focal_layoutText(4) : 0;
            if (code) {
                Clay_String text = {.chars = code,
                    .length = (int32_t)Focal_Grid_coordinate(code, grid, index)};
                CLAY(FOCAL_ID("coordinate"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                        .offset = {(float)theme->grid_code_inset_x,
                                   (float)theme->grid_code_inset_y},
                        .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                         .parent = CLAY_ATTACH_POINT_LEFT_TOP}},
                }) {
                    CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = theme->grid_code_size,
                        .textColor = theme->grid_code,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Quick menu tiles",
              .description = "A numbered quick menu grid uses pictograms and highlights the active tile.", .height = 235) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_Grid grid = {
            FOCAL_QUICK_MENU_GRID_LAYOUT, .coordinates = 1,
        };
        FOCAL_GRID(.grid = &grid, .count = 8, .focused = 2, .tile = preview_icon_tile, .context = (void *)&grid);
    }
}
#endif
