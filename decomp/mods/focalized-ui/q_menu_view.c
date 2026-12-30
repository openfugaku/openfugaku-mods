/* Q's tiles, value strip and hints, drawn the same way for every body. The
 * data is the body's (focal_q_menu.h); the session around it (keys, the
 * assignment page, when Q is up) stays with each body's app. */
#include "q_menu_view.h"
#include "q_menu_view_state.h"
#include "q_value.h"
#include "focal_components.h"
#include "focal_lazy_list.h"
#include "fm_focal_host.h"
#include "focal_scroll_view.h"
#include "focal_ui.h"
#include <stdint.h>
#include <string.h>

static const struct Focal_Grid q_grid = {FOCAL_QUICK_MENU_GRID_LAYOUT};

#define Q_TEXT_WIDTH (q_grid.tile_width - 12u)

/* The tiles of a set in fewer columns than Q's own four are larger, their art and text with them. */
enum { LARGE_LEFT = 114, LARGE_WIDTH = 198, LARGE_HEIGHT = 102, LARGE_GAP = 95 };

/* In percent of Q's own; 0 there. */
static unsigned int tile_scale(const struct Focalized_QContent *content)
{
    return content->middle && content->columns && content->columns < q_grid.columns ?
        LARGE_HEIGHT * 100u / q_grid.tile_height : 0u;
}

static int text_tile(const struct Focalized_QContent *content, unsigned int tile)
{
    return content->text_size && content->tiles[tile][0].kind == FOCALIZED_Q_VALUE_TEXT;
}

/* A focused text tile is light with black ink, except in a flat look. */
static int light_tile(const struct Focalized_QContent *content, unsigned int tile)
{
    return text_tile(content, tile) && !Focal_theme()->q_tile_flat;
}

/* The strip shows one tile's values and tells Q which value it settles on. */
struct q_strip_props {
    uint32_t id;
    struct Focalized_QValues values;
    void (*selected)(void *context, unsigned int key);
    void *context;
    unsigned int tile;
    unsigned char dark_ink;
    unsigned char text_size;
    /* The tile's still label (see qv.still): cells draw only what follows
     * it, through a window beside it, one `pitch` apart. */
    unsigned char still;
    float pitch;
    unsigned int window_width;
    /* With the label above the number: the cell is as wide as the tile and
     * centres each number on `centre`, as stock's tile does; `widths` holds
     * each value's number width. */
    float centre;
    const unsigned short *widths;
};

#define qv Focalized_qViewState

/* ---- The focused tile's value strip ---------------------------------- */

static int same_piece(const struct Focalized_QArtwork *a, const struct Focalized_QArtwork *b)
{
    return a->kind == b->kind && a->id == b->id && a->width == b->width &&
           a->height == b->height && a->left == b->left && a->ink == b->ink &&
           a->paint_set == b->paint_set && a->fixed_ink == b->fixed_ink &&
           !strcmp(a->text.utf8, b->text.utf8);
}

static unsigned int piece_width(const struct Focalized_QArtwork *art)
{
    return art->ink && art->ink < art->width ? art->ink : art->width;
}

/* The strip tile's still label, read again only when its value list
 * changes (a step keeps the list). Every value must carry the label: a
 * tile with any other value moves its values whole. */
static void still_label(void)
{
    const struct Focalized_QValues *values = &qv.values;
    struct Focalized_QArtwork art[2];
    unsigned int i, carrying = 0, width = 0, height = 0, gap = 0, above = 1;
    if (values->count && values->setting == qv.still_setting && values->count == qv.still_count &&
        values->keys[0] == qv.still_first && values->keys[values->count - 1] == qv.still_last)
        return;
    qv.still_setting = values->setting;
    qv.still_count = values->count;
    qv.still_first = values->count ? values->keys[0] : 0;
    qv.still_last = values->count ? values->keys[values->count - 1] : 0;
    qv.still = 0;
    if (values->count < 2 || values->count > 64u) return;
    for (i = 0; i < values->count; ++i) {
        Focalized_qValueArtwork(values->setting, values->keys[i], art);
        /* A label piece, then a drawn piece or a text number (a mod's value
         * beside its logo); any other text value is fitted as a whole. */
        if (art[0].kind != FOCALIZED_Q_VALUE_VECTOR ||
            (art[1].kind != FOCALIZED_Q_VALUE_VECTOR &&
             !(art[1].kind == FOCALIZED_Q_VALUE_TEXT && art[1].ink)))
            return;
        if (!carrying) {
            qv.label = art[0];
            gap = art[0].gap ? art[0].gap : art[1].gap;
        } else if (!same_piece(&qv.label, &art[0])) {
            return;
        }
        ++carrying;
        above = above && Focalized_qBodyLabelAbove(&art[0], &art[1]);
        {
            const unsigned int number = art[1].kind == FOCALIZED_Q_VALUE_VECTOR ?
                piece_width(&art[1]) : Focalized_qNumberWidth(&art[1]);
            qv.number_width[i] = (unsigned short)number;
            if (number > width) width = number;
        }
        if (art[1].height > height) height = art[1].height;
    }
    if (carrying < 2 || !width || !height) return;
    qv.label_space = piece_width(&qv.label) + gap;
    qv.window_width = width;
    qv.window_height = height;
    qv.label_above = (unsigned char)above;
    qv.still = 1;
    qv.anchor_due = 1;
}

static void still_anchor(void)
{
    struct Focalized_QArtwork art[2];
    float number, rest;
    qv.anchor_due = 0;
    qv.anchor = 0.0f;
    if (!qv.still || qv.values.current >= qv.values.count) return;
    Focalized_qValueArtwork(qv.values.setting, qv.values.keys[qv.values.current], art);
    number = (float)(art[1].kind == FOCALIZED_Q_VALUE_VECTOR ? piece_width(&art[1]) :
                     Focalized_qNumberWidth(&art[1]));
    rest = (float)q_grid.tile_width - (float)qv.label_space - number;
    if (rest > 0.0f) qv.anchor = rest * 0.5f;
}

/* Step stock's value toward the one the strip settled on, one native dial
 * step a frame; stock takes each at once and its value is read again. A
 * step that passes it (stock skips that value) ends the drive, and the strip
 * returns to stock's value. A step stock refuses waits for the next frame. */
static void drive(void)
{
    unsigned int wanted = qv.values.count, index;
    int direction;
    if (qv.wanted_key == Q_NO_KEY) return;
    for (index = 0; index < qv.values.count; ++index)
        if (qv.values.keys[index] == qv.wanted_key) wanted = index;
    if (wanted == qv.values.count || qv.values.current >= qv.values.count ||
        qv.values.current == wanted) {
        qv.wanted_key = Q_NO_KEY;
        qv.drive_direction = 0;
        return;
    }
    direction = wanted > qv.values.current ? 1 : -1;
    if (qv.drive_direction && direction != qv.drive_direction) {
        qv.wanted_key = Q_NO_KEY;
        qv.drive_direction = 0;
        return;
    }
    qv.drive_direction = direction;
    if (Focalized_qAdjust(direction)) {
        Focalized_QValues(qv.strip_tile, &qv.values);
        still_label();
    }
    Focal_relayout(0);
}

/* QValueStrip's caller owns one id. Its scroll view is that root; its lazy
 * list is a private child reached only through these component operations. */
static uint32_t strip_list_id(uint32_t strip)
{
    return Focal_id(strip, CLAY_STRING("q-values")).id;
}

static int strip_follow(uint32_t strip, const struct Focal_Gesture *gesture)
{
    return Focal_ScrollView_followID(strip, gesture);
}

static int strip_metrics(uint32_t strip, struct Focal_ScrollMetrics *metrics)
{
    return Focal_ScrollView_metrics(strip, metrics);
}

static uint32_t strip_focused(uint32_t strip, uint32_t absent)
{
    return Focal_LazyList_focused(strip_list_id(strip), absent);
}

static int strip_focus(uint32_t strip, uint32_t index, uint32_t now_ms)
{
    return Focal_LazyList_focus(strip_list_id(strip), index, now_ms);
}

static float value_pitch(const void *context, uint32_t index)
{
    const struct q_strip_props *props = context;
    (void)index;
    /* A fixed pitch: the window has no width before its first layout, and a
     * pitch changing under the scroll offset would land on another value. */
    if (props->pitch > 0.0f) return props->pitch;
    /* One value fills the dial frame: the strip pages through values. */
    float width = Focal_Layer_width(props->id);
#ifdef FOCAL_XT3_Q_PIECE_GAP
    /* A value beside the frame is laid out before its icons arrive, wider than it ends up, and only
     * a value on screen is laid out again: kept this far off, it does not reach into the tile. */
    if (width > 0.0f) return width + 24.0f;
#endif
    return width > 0.0f ? width : (float)q_grid.tile_width;
}

static void value_cell(const void *props)
{
    const struct Focal_LazyRow *cell = props;
    const struct q_strip_props *strip = cell->context;
    const Clay_Color ink = strip->dark_ink ? (Clay_Color){0, 0, 0, 255} : Focal_theme()->text;
    if (strip->still) {
        /* What follows the still label, from the window's left edge; under a
         * label above, each number centred where stock's tile centres it. */
        float left = 0.0f;
        if (strip->widths) {
            left = strip->centre - 0.5f * (float)strip->widths[cell->index] + 0.5f;
            if (left < 0.0f) left = 0.0f;
        }
        CLAY(FOCAL_ID("cell"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {.left = (uint16_t)left},
                       .childAlignment = {.x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            FOCAL_KEYED("q-value")
                FOCALIZED_Q_VALUE(.setting = strip->values.setting,
                                  .key = strip->values.keys[cell->index], .color = ink,
                                  .index = cell->index, .piece = 2,
                                  .max_width = strip->window_width);
        }
        return;
    }
    CLAY(FOCAL_ID("cell"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        FOCAL_KEYED("q-value")
            FOCALIZED_Q_VALUE(.setting = strip->values.setting,
                              .key = strip->values.keys[cell->index], .color = ink,
                              .index = cell->index, .max_width = Q_TEXT_WIDTH,
                              .text_size = strip->text_size);
    }
}

static uint32_t value_key(const void *context, uint32_t index)
{
    const struct q_strip_props *props = context;
    return props->values.keys[index] + 1u;
}

/* The value at the strip's center changed (a pan, its fling or its snap). A
 * move the page itself asked for (a dial step's follow) is not a choice: the
 * strip's own animation passes intermediate values, and driving stock back
 * through them would undo the steps the user made. */
static void value_focus(void *context, uint32_t index)
{
    const struct q_strip_props *props = context;
    if (qv.following) return;
    if (index < props->values.count)
        props->selected(props->context, props->values.keys[index]);
}

static void value_selected(void *context, uint32_t index)
{
    value_focus(context, index);
}

static void select_value(void *context, unsigned int key)
{
    (void)context;
    qv.wanted_key = key;
    qv.drive_direction = 0;
    FM_FocalHost_schedule();
}

/* The strip lays out alone (a root sublayer): Q's screen is laid out again
 * with every stock change, including each dial step a drag makes, and
 * declaring the list again each time would restart its cells. */
static void value_strip(struct q_strip_props props)
{
    static const struct Focal_ScrollViewStyle style = {.horizontal = 1};
    FOCAL_COMPONENT(QValueStrip) {
        /* The list's cells and callbacks run after this pass: they read the
         * props kept here. */
        struct q_strip_props *strip_props = FOCAL_STATE(struct q_strip_props);
        if (strip_props) {
            *strip_props = props;
            const struct Focal_LazyListProps values = {
                .count = strip_props->values.count, .row_length = value_pitch, .row = value_cell,
                .row_key = value_key, .on_focus = value_focus, .context = strip_props,
                .on_select = value_selected,
                .centered_focus = 1, .focus = {.index = strip_props->values.current}};
            FOCAL_SCROLL_VIEW((Clay_ElementId){.id = strip_props->id}, &style,
                               .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                Focal_LazyList((Clay_ElementId){.id = strip_list_id(strip_props->id)}, &values);
                /* Native Q keys reach the root; the strip follows touches. */
                Focal_focus(0, 0);
            }
        }
    }
}
FOCAL_MEMOIZABLE(value_strip, struct q_strip_props)

struct q_chevron_action {
    unsigned int index;
};

static int q_chevron_tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct q_chevron_action *action = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED)
        (void)Focalized_qAdjust(action->index ? 1 : -1);
    return 1;
}

static void tile_chevrons(const struct Focal_Theme *theme)
{
    for (unsigned int i = 0; i < 2; ++i) {
        /* Align the same stroke at its mirrored optical anchor, a chevron
         * gap outside the focused tile. */
        float anchor = (float)((theme->popup_pointer_size * (i ? 9u : 15u) + 12u) / 24u);
        FOCAL_COMPONENT(QTileChevron) {
          FOCAL_KEYED(i) {
        struct q_chevron_action *action = Focal_hasContext() ?
            FOCAL_STATE(struct q_chevron_action) : 0;
        if (action) {
            action->index = i;
            (void)Focal_Gesture_attach(FOCAL_ID("hit").id,
                FOCAL_GESTURE_TAP, 0, q_chevron_tapped, action);
        }
        FOCAL_LAYER(FOCAL_ID("hit"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->popup_pointer_size),
                                  CLAY_SIZING_FIXED(theme->popup_pointer_size)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                    .parent = i ? CLAY_ATTACH_POINT_RIGHT_CENTER : CLAY_ATTACH_POINT_LEFT_CENTER},
                .offset = {.x = i ? theme->live_chevron_gap - anchor :
                                    -(theme->live_chevron_gap + anchor)}},
            .interactive = true,
        ) { FOCAL_FLOATING_CHEVRON(
            .direction = i ? FOCAL_CHEVRON_FORWARD : FOCAL_CHEVRON_BACK,
            .style = FOCAL_CHEVRON_LIVE,
            .z_index = FOCAL_ICON_SHADOW_Z); }
          }
        }
    }
}

/* One tile's value, and the value strip when this tile holds it. */
/* `still`: 1 through the window beside the label, 2 across the tile under it. */
static void tile_strip(const struct Focalized_QContent *content, unsigned int index, int still)
{
    const float tile = (float)q_grid.tile_width;
    qv.strip_id = FOCAL_ID("q-value-strip").id;
    const Clay_ElementId frame_id = FOCAL_ID("q-value-strip-frame");
    const struct q_strip_props strip_props = {
        .id = qv.strip_id, .values = qv.values,
        .selected = select_value, .context = 0, .tile = index,
        .dark_ink = light_tile(content, index), .text_size = content->text_size,
        .still = (unsigned char)still,
        /* One value per window (or tile): the strip centres the selected
         * one in it; across the tile its number rests where the window is. */
        .pitch = still == 2 ? tile : still ? (float)qv.window_width : 0.0f,
        .window_width = still ? qv.window_width : 0,
        .centre = still == 2 ? 0.5f * (tile + (float)qv.label_space) : 0.0f,
        .widths = still == 2 ? qv.number_width : 0};
    FOCAL_LAYER_MEMO(frame_id,
                   value_strip, &strip_props,
                   .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                   .floating = {.attachTo = CLAY_ATTACH_TO_PARENT});
}

static void tile_value(const struct Focalized_QContent *content, unsigned int index,
                       Clay_Color color, int strip)
{
    if (strip && qv.still && !text_tile(content, index)) {
        /* The label, still at its anchor; the strip moves what follows it
         * through a window beside it, each value from the window's left. */
        CLAY(FOCAL_ID("q-still-frame"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {.left = (uint16_t)(qv.anchor + 0.5f)},
                       .childAlignment = {.x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            CLAY(FOCAL_ID("q-still-value"), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                           .layoutDirection = CLAY_LEFT_TO_RIGHT,
                           .childAlignment = {.x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER}},
            }) {
                CLAY(FOCAL_ID("q-still-label"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED((float)qv.label_space), CLAY_SIZING_FIT(0)},
                               .childAlignment = {.x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    FOCALIZED_Q_VALUE(.art = &qv.label, .color = Focal_theme()->text,
                                      .index = index, .piece = 1);
                }
                CLAY(FOCAL_ID("q-value-window"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED((float)qv.window_width),
                                          CLAY_SIZING_FIXED((float)qv.window_height)}},
                }) {
                    if (!qv.label_above) tile_strip(content, index, 1);
                }
            }
            /* Under a label above the numbers the strip spans the tile. */
            if (qv.label_above) tile_strip(content, index, 2);
        }
        return;
    }
    const unsigned int scale = tile_scale(content);
    FOCALIZED_Q_VALUE(.art = content->tiles[index], .color = color, .index = index,
                      .max_width = scale ? LARGE_WIDTH - 12u : Q_TEXT_WIDTH,
                      .text_size = scale ? content->text_size * scale / 100u : content->text_size,
                      .scale = (unsigned short)scale);
    /* Over the tile, at its size; the tile keeps its value's width. */
    if (strip) tile_strip(content, index, 0);
}

static void tile_content(unsigned int index, const void *context)
{
    const struct Focalized_QContent *content = context;
    const struct Focal_Theme *theme = Focal_theme();
    int strip = index == qv.strip_tile;
    Clay_Color color = content->held[index] ? theme->text_disabled : theme->text;
    if (index == content->focused && light_tile(content, index))
        color = (Clay_Color){0, 0, 0, 255};
    /* Under the strip the value only sizes the tile. */
    if (strip) color.a = 0;
    /* A body whose values are plates draws the one its strip shows on the
     * picker's well; the grid's raised face is behind it. */
    if (strip && !text_tile(content, index) && Focalized_qBodyValueWell()) {
        CLAY(FOCAL_ID("q-value-well"),
             Focal_PickerWell(q_grid.tile_width, q_grid.tile_height, 1)) {
            tile_value(content, index, color, strip);
        }
    } else {
        tile_value(content, index, color, strip);
    }
    if (index == content->focused && !content->held[index]) tile_chevrons(theme);
}

static void q_tile(void *context, unsigned int index, int focused)
{
    const struct Focal_Grid *grid = context;
    /* Give each keyed tile its own damage bounds. The floating chevrons
     * outside the tile have their own bounds too. No tile bitmap is kept. */
    FOCAL_LAYER(FOCAL_ID("q-cell"),
        .layout = {.sizing = {CLAY_SIZING_FIT(grid->tile_width),
                              CLAY_SIZING_FIXED(grid->tile_height)}}) {
        FOCAL_GRID_TILE(.grid = grid, .index = index, .focused = focused,
                        .light_focus = focused && light_tile(grid->context, index));
    }
}

/* The EXR II bodies have neither this nor Focalized_qStep: a swipe there moves no value. */
extern unsigned int Focalized_qFocused(void) __attribute__((weak));

/* Steps mode: the finger's way across the tile in values, a value every Q_SWIPE_STEP layout units, to the left the next
 * one, as the strip would show it. Each step goes the dial's way: applied at once, and the page draws the newest when
 * the frame in flight is shown. One report steps Q_SWIPE_STEPS at most. */
enum { Q_SWIPE_STEP = 64, Q_SWIPE_STEPS = 3 };
static void swipe(float along)
{
    const int at = (int)(-along / (float)Q_SWIPE_STEP), direction = at > qv.swipe_at ? 1 : -1;
    int steps = (at - qv.swipe_at) * direction;
    qv.swipe_at = at;
    if (!Focalized_qStep || !Focalized_qFocused || Focalized_qFocused() != qv.swipe_tile) return;
    for (steps = steps > Q_SWIPE_STEPS ? Q_SWIPE_STEPS : steps; steps > 0; --steps) Focalized_qStep(direction);
}

/* A horizontal pan on a tile without the strip focuses it and drives the
 * strip it then declares. */
static int pan(void *context, unsigned int tile, const struct Focal_Gesture *gesture)
{
    const struct Focalized_QContent *content = context;
    float along = gesture->translation_x, across = gesture->translation_y;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return tile < 16 && tile != qv.strip_tile && !content->held[tile];
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return (along < 0 ? -along : along) > (across < 0 ? -across : across);
    case FOCAL_GESTURE_BEGAN:
        qv.dragged_tile = tile;
        qv.swipe_tile = tile;
        qv.swipe_at = 0;
        Focalized_qFocus(tile);
        FM_FocalHost_schedule();
        return 1;
    case FOCAL_GESTURE_CHANGED:
    case FOCAL_GESTURE_ENDED:
    case FOCAL_GESTURE_CANCELED:
        if (qv.steps) swipe(along);
        else if (qv.strip_tile != Q_NO_TILE && qv.strip_tile == qv.dragged_tile)
            (void)strip_follow(qv.strip_id, gesture);
        if (gesture->phase != FOCAL_GESTURE_CHANGED) qv.dragged_tile = Q_NO_TILE;
        return 1;
    default:
        return 0;
    }
}

static void tile_tapped(void *context, unsigned int index)
{
    (void)context;
    Focalized_qFocus(index);
}

static const struct Focal_GridDelegate tile_input = {
    .tapped = tile_tapped, .panned = pan,
};

/* The tiles of a set by its size, as stock lays them out: rows closer together the more there are, all of them about
 * one line, and four tiles as two by two larger ones. */
void Focalized_QPlaceSet(struct Focal_Grid *grid, unsigned int count, unsigned int set_columns, unsigned int middle)
{
    enum { ROWS_4 = 96, ROWS_3 = 120, ROWS_2 = 140, ROWS_2_LARGE = 160 };
    const unsigned int columns = set_columns ? set_columns : grid->columns;
    const unsigned int rows = (count + columns - 1u) / columns;
    unsigned int pitch = rows >= 4u ? ROWS_4 : rows == 3u ? ROWS_3 : ROWS_2, height;
    if (columns < grid->columns) {
        pitch = ROWS_2_LARGE;
        grid->inset_left = LARGE_LEFT;
        grid->tile_width = LARGE_WIDTH;
        grid->tile_height = LARGE_HEIGHT;
        grid->column_gap = LARGE_GAP;
    }
    grid->columns = (unsigned short)columns;
    grid->row_gap = (unsigned short)(pitch - grid->tile_height);
    height = rows ? (rows - 1u) * pitch + grid->tile_height : 0;
    grid->inset_top = (unsigned short)(middle > height / 2u ? middle - height / 2u : 0u);
}

void Focalized_QView(const struct Focalized_QContent *content)
{
    static struct Focal_Grid grid;
    if (!qv.titles_prepared) {
        struct Focal_Row title;
        for (unsigned int tile = 0; tile < 16; ++tile) {
            Focalized_qTitle(tile, &title);
            Focal_PopupTitleBar_prefetch(&title, FOCAL_TITLE_APPEARANCE_LIVE);
        }
        qv.titles_prepared = 1;
    }
    grid = q_grid;
    if (content->middle) Focalized_QPlaceSet(&grid, content->count, content->columns, content->middle);
    grid.live = 1;
    grid.content = tile_content;
    grid.context = (void *)content;
    CLAY(CLAY_ID("focalized-ui-q"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
    }) {
        FOCAL_LAYER(FOCAL_ID("q-heading"),
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}) {
            FOCAL_POPUP_TITLE_BAR(.title = &content->title,
                                  .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
        }
        CLAY(CLAY_ID("focalized-ui-q-grid"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        }) {
            FOCAL_GRID(
                .grid = &grid, .count = content->middle ? content->count : 16, .focused = content->focused,
                .tile = q_tile, .context = &grid,
                .delegate = &tile_input, .input_context = (void *)content,
            );
        }
        FOCAL_KEY_ACTION_ROW(
            /* A body with one hint leaves the second empty. */
            .hints = content->hints,
            .count = content->hints[1].text_resource || content->hints[1].text ? 2 : 1,
            .placement = FOCAL_KEY_ACTION_BAR,
            .anchor = CLAY_ID("focalized-ui-q").id,
        );
    }
    Focal_focus(0, 0);
}

void Focalized_QViewSample(const struct Focalized_QContent *content,
                            enum Focalized_QStripMode mode)
{
    unsigned int prior = qv.strip_tile;
    uint32_t scroll, to, from;
    struct Focal_ScrollMetrics metrics;
    qv.steps = mode == FOCALIZED_Q_STEPS;
    if (qv.steps) mode = FOCALIZED_Q_STATIC;
    qv.strip_tile = Q_NO_TILE;
    if (mode != FOCALIZED_Q_STATIC && content->focused < 16 && !content->held[content->focused]) {
        Focalized_QValues(content->focused, &qv.values);
        still_label();
        if (qv.values.count > 1 && qv.values.current < qv.values.count)
            qv.strip_tile = content->focused;
        if (qv.strip_tile != prior || qv.anchor_due) still_anchor();
    }
    if (qv.strip_tile != prior) {
        qv.wanted_key = Q_NO_KEY;
        qv.drive_direction = 0;
        return;
    }
    if (qv.strip_tile == Q_NO_TILE) return;
    drive();
    scroll = qv.strip_id;
    to = qv.values.current;
    from = strip_focused(scroll, to);
    /* Follow the dial only when a touch gesture has no outstanding value. */
    if (qv.wanted_key == Q_NO_KEY && from != to &&
        strip_metrics(scroll, &metrics)) {
        qv.following = 1;
        strip_focus(scroll, to, Focal_nowMs());
        qv.following = 0;
    }
}

/* The pages hot code enters (the X-T20's cold text page references). */
void (*const Focalized_QViewDrawPage)(const struct Focalized_QContent *content) = Focalized_QView;
void (*const Focalized_QViewSamplePage)(const struct Focalized_QContent *content,
                                                enum Focalized_QStripMode mode) =
    Focalized_QViewSample;
