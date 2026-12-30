/* A column of adjustment rows: choice strips and sliding scales. */
#include "AdjustmentList.h"
#include "ChoiceStrip.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_gesture.h"
#include "focal_row_window.h"
#include "focal_scroll_view.h"

#include <stdint.h>
#include <string.h>

/* Rows in the column. */
#define ADJUSTMENT_ROWS 40u
#define ADJUSTMENT_NONE UINT32_MAX

struct adjustment_state {
    struct Focal_AdjustmentListProps props;
    struct Focal_AdjustmentStyle style;
    struct Focal_DialStyle dial_style;
    float width, row_height, control_width;
    uint32_t scroll_id;
    uint8_t centered; /* the entry row was centered when the column opened */
    /* The rows the last pass declared. */
    uint32_t first_row, end_row;
    uint32_t list_id;
};

uint32_t Focal_AdjustmentList_row(uint32_t list, uint32_t row)
{
    return Focal_idIndexed(list, CLAY_STRING("adjustment-row"), row).id;
}

/* A row's focus group member: the element filling its layer. */
static uint32_t row_member(uint32_t list, uint32_t row)
{
    return Focal_childID(Focal_AdjustmentList_row(list, row), 0);
}

static uint32_t scroll_of(uint32_t list)
{
    return Focal_idIndexed(list, CLAY_STRING("adjustment-scroll"), 0).id;
}

static int clamp_index(int value, unsigned int count)
{
    if (value < 0) return 0;
    if (count && value >= (int)count) return (int)count - 1;
    return value;
}

static int read_row(const struct adjustment_state *state, uint32_t index,
                    struct Focal_AdjustmentRow *row)
{
    memset(row, 0, sizeof *row);
    if (index >= state->props.count || !state->props.source || !state->props.source->row)
        return 0;
    state->props.source->row(state->props.context, index, row);
    return row->count != 0;
}

static void read_choice(const struct adjustment_state *state, uint32_t row,
                        uint32_t index, struct Focal_ResolvedArtwork *choice)
{
    memset(choice, 0, sizeof *choice);
    if (state->props.source && state->props.source->choice)
        state->props.source->choice(state->props.context, row, index, choice);
}

static void request(struct adjustment_state *state, uint32_t row, int value)
{
    struct Focal_AdjustmentRow data;
    if (!read_row(state, row, &data)) return;
    value = clamp_index(value, data.count);
    if (value != data.current && state->props.delegate && state->props.delegate->set)
        state->props.delegate->set(state->props.context, row, (uint32_t)value);
}

static void strip_choice(const void *context, uint32_t row, uint32_t index,
                         struct Focal_ResolvedArtwork *out)
{
    read_choice(context, row, index, out);
}

static void strip_chosen(void *context, uint32_t row, uint32_t value)
{
    request(context, row, (int)value);
}

static const struct Focal_ChoiceStripSource strip_source = {.choice = strip_choice};
static const struct Focal_ChoiceStripDelegate strip_delegate = {.chosen = strip_chosen};

static const struct Focal_DialSource dial_source = {.label = strip_choice};
static const struct Focal_DialDelegate dial_delegate = {.chosen = strip_chosen};

static void switch_choice(const void *context, uint32_t row, uint32_t index,
                          struct Focal_ResolvedArtwork *out)
{
    read_choice(context, row, index, out);
}

static void switch_chosen(void *context, uint32_t row, uint32_t value)
{
    request(context, row, (int)value);
}

static const struct Focal_SwitchSource switch_source = {.choice = switch_choice};
static const struct Focal_SwitchDelegate switch_delegate = {.chosen = switch_chosen};

/* Fit wide vectors inside their cell while retaining their proportions. */
static unsigned int artwork_height(const struct Focal_ResolvedArtwork *artwork,
                                   unsigned int height, unsigned int width)
{
    if (artwork->width && artwork->height &&
        artwork->width * height > width * artwork->height)
        return width * artwork->height / artwork->width;
    return height;
}

static Clay_TextElementConfig text_config(unsigned int size, Clay_Color color,
                                          uint16_t font)
{
    return (Clay_TextElementConfig){.fontSize = (uint16_t)size, .textColor = color,
                                    .fontId = font, .wrapMode = CLAY_TEXT_WRAP_NONE};
}

/* ---- Scales ------------------------------------------------------------ */

static void scale_control(struct adjustment_state *state, uint32_t index,
                          const struct Focal_AdjustmentRow *row, int focused)
{
    FOCAL_DIAL(index, .source = &dial_source, .delegate = &dial_delegate,
        .context = state, .item = index,
        .count = row->count, .current = row->current, .zero = row->zero,
        .width = state->control_width,
        .height = state->row_height - state->style.line_top - state->style.line_bottom,
        .focused = (uint8_t)focused, .changed = row->changed,
        .inert = (uint8_t)!!(state->props.options & FOCAL_ADJUSTMENT_INERT));
}

/* ---- Rows -------------------------------------------------------------- */

struct adjustment_group {
    struct Focal_ResolvedArtwork icon;
    uint32_t first, end, focused;
};

/* Find the complete group even if its heading is above the layout window. */
static void read_group(const struct adjustment_state *state, uint32_t index,
                       const struct Focal_AdjustmentRow *row, struct adjustment_group *group)
{
    struct Focal_AdjustmentRow head = *row, next;
    uint32_t first = index, end = index + 1;
    while (first > 0 && head.count && head.continues) {
        --first;
        (void)read_row(state, first, &head);
    }
    while (read_row(state, end, &next) && next.continues) ++end;
    *group = (struct adjustment_group){.icon = head.icon, .first = first, .end = end,
                                       .focused = ADJUSTMENT_NONE};
    for (uint32_t i = first; i < end; ++i)
        if (Focal_focused(row_member(state->list_id, i))) group->focused = i;
}

static void icon_cell(const struct adjustment_state *state, uint32_t index,
                      uint32_t first, uint32_t count, int focused,
                      const struct Focal_ResolvedArtwork *icon)
{
    const struct Focal_AdjustmentStyle *style = &state->style;
    const int divider = state->props.options & FOCAL_ADJUSTMENT_DIVIDER;
    const Clay_BorderElementConfig line = Focal_Material_surface(
        Focal_theme()->material, FOCAL_SURFACE_DIVIDER).edge;
    CLAY(FOCAL_ID("icon-cell"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->icon_column + 1u),
                              CLAY_SIZING_FIXED(state->row_height)}},
        .clip = {.vertical = true,
                 .childOffset = {.y = -(float)(index - first) * state->row_height}},
        .border = {.color = line.color, .width = {.right = divider ? line.width.top : 0u}},
    }) {
        CLAY(FOCAL_ID("icon-group"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->icon_column),
                                  CLAY_SIZING_FIXED((float)count * state->row_height)},
                       .padding = {.bottom = style->line_bottom > style->line_top ?
                           (uint16_t)(style->line_bottom - style->line_top) : 0u},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            FOCAL_KEYED("row-icon") {
                Focal_Artwork((struct Focal_ArtworkProps){
                    .artwork = icon,
                    .height = icon->kind == FOCAL_ARTWORK_GLYPH ? Focal_theme()->icon_size :
                        artwork_height(icon, style->icon_height, style->icon_column),
                    .color = focused ? style->icon_focused : style->icon,
                });
            }
        }
    }
}

/* What a row's layer is laid out from: it lays out again only when these
 * bytes change. `key` covers the row's value and the list's look. */
struct adjustment_row_props {
    struct adjustment_state *state;
    uint32_t key;
    uint32_t index, first, end, focused;
    uint8_t last;
};

static void adjustment_row(struct adjustment_row_props props)
{
    struct adjustment_state *state = props.state;
    const struct Focal_AdjustmentStyle *style = &state->style;
    const uint32_t index = props.index;
    struct Focal_AdjustmentRow row, head;
    if (!read_row(state, index, &row)) return;
    const struct Focal_ResolvedArtwork *icon = &row.icon;
    if (props.first != index) {
        (void)read_row(state, props.first, &head);
        icon = &head.icon;
    }
    const int own = props.focused == index;
    const uint8_t inert = (uint8_t)!!(state->props.options & FOCAL_ADJUSTMENT_INERT);
    CLAY(((Clay_ElementId){.id = row_member(state->list_id, index)}), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .interactive = true, .focusable = true,
    }) {
        icon_cell(state, index, props.first, props.end - props.first,
                  props.focused != ADJUSTMENT_NONE, icon);
        CLAY(FOCAL_ID("control"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {0, style->line_right, style->line_top, style->line_bottom}},
        }) {
            if (row.kind == FOCAL_ADJUSTMENT_SCALE)
                scale_control(state, index, &row, own);
            else if (row.kind == FOCAL_ADJUSTMENT_CHOICES && index < ADJUSTMENT_ROWS)
                FOCAL_CHOICE_STRIP(index, .source = &strip_source,
                    .delegate = &strip_delegate, .context = state, .item = index,
                    .count = row.count, .current = row.current,
                    .geometry_revision = state->props.geometry_revision,
                    .focused = own, .changed = row.changed,
                    .width = state->control_width,
                    .inert = inert,
                    .height = state->row_height - style->line_top - style->line_bottom);
            else if (row.kind == FOCAL_ADJUSTMENT_SWITCH)
                FOCAL_SWITCH(index, .source = &switch_source,
                    .delegate = &switch_delegate, .context = state, .item = index,
                    .count = row.count, .current = row.current,
                    .focused = own, .changed = row.changed, .width = state->control_width,
                    .inert = inert,
                    .height = state->row_height - style->line_top - style->line_bottom);
        }
        if (!props.last && state->props.options & FOCAL_ADJUSTMENT_SEPARATORS) {
            const float left = index + 1 < props.end ? style->icon_column + 1.0f : 0.0f;
            const Clay_BorderElementConfig line = Focal_Material_surface(
                Focal_theme()->material, FOCAL_SURFACE_DIVIDER).edge;
            CLAY(FOCAL_ID("separator"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(state->width - left),
                                      CLAY_SIZING_FIXED(line.width.top)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_BOTTOM,
                                     .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                    .offset = {.x = left}},
                .backgroundColor = line.color,
            }) {}
        }
    }
}
FOCAL_MEMOIZABLE(adjustment_row, struct adjustment_row_props)

static void row_view(struct adjustment_state *state, uint32_t index, struct adjustment_group *group)
{
    struct {
        struct Focal_AdjustmentRow row;
        struct Focal_ResolvedArtwork icon;
        struct Focal_MaterialOptions material;
        uint32_t revision;
        uint32_t geometry_revision;
        float width;
        uint8_t options;
    } look;
    struct adjustment_row_props props;
    memset(&look, 0, sizeof look);
    memset(&props, 0, sizeof props);
    if (!read_row(state, index, &look.row)) return;
    if (index >= group->end) read_group(state, index, &look.row, group);
    look.icon = group->icon;
    look.material = Focal_theme()->material;
    look.revision = state->props.revision;
    look.geometry_revision = state->props.geometry_revision;
    look.width = state->width;
    look.options = state->props.options;
    props.state = state;
    props.key = Focal_LayerLayout_propsHash(&look, (uint32_t)sizeof look);
    props.index = index;
    props.first = group->first;
    props.end = group->end;
    props.focused = group->focused;
    props.last = index + 1 >= state->props.count;
    const Clay_ElementId layer = {.id = Focal_AdjustmentList_row(state->list_id, index)};
    FOCAL_LAYER_MEMO(layer, adjustment_row, &props,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(state->row_height)}},
        .interactive = true);
}

/* Rows this far beyond the window are declared; the column lays out again
 * when the window nears the end of what it declared. */
#define ADJUSTMENT_MARGIN 4u

static struct Focal_Rows rows_of(const struct adjustment_state *state)
{
    return (struct Focal_Rows){state->props.count,
                               state->row_height > 0.0f ? state->row_height : 1.0f};
}

static void wanted_rows(const struct adjustment_state *state, const struct Focal_ScrollView *view,
                        uint32_t *first, uint32_t *end)
{
    const struct Focal_Rows rows = rows_of(state);
    const float h = rows.length;
    struct Focal_RowRange visible, motion;
    if (view && view->placed) {
        const struct Focal_ScrollWindow window = Focal_ScrollView_window(view);
        visible = Focal_Rows_in(&rows, window.visible_start, window.visible_end);
        motion = Focal_Rows_in(&rows, window.motion_start, window.motion_end);
    } else {
        const float title = state->props.title && state->props.title[0] ? Focal_theme()->title_height : 0;
        const float viewport = Focal_screenSize().height - title;
        const float limit = (float)state->props.count * h - viewport;
        /* Use the same centered window as initial placement. Declaring a
         * whole screen on either side of focus exceeds the layout budget. */
        float from = (float)state->props.preferred * h - (viewport - h) / 2.0f;
        if (from > limit) from = limit;
        if (from < 0.0f) from = 0.0f;
        visible = motion = Focal_Rows_in(&rows, from, from + viewport);
    }
    const struct Focal_RowRange wanted =
        Focal_RowRange_wanted(visible, motion, ADJUSTMENT_MARGIN, rows.count);
    *first = wanted.first;
    *end = wanted.end;
}

static int place_rows(void *context, uint16_t layer, double now_ms)
{
    struct adjustment_state *state = context;
    struct Focal_ScrollMetrics view;
    (void)layer;
    if (!Focal_ScrollView_metrics(state->scroll_id, &view)) return 0;
    struct Focal_ScrollMetrics mirror;
    if (state->props.mirror && Focal_ScrollView_metrics(scroll_of(state->props.mirror), &mirror) &&
        mirror.offset != view.offset)
        (void)Focal_ScrollView_scrollToID(scroll_of(state->props.mirror), view.offset, 1,
                                          (uint32_t)now_ms);
    const float h = state->row_height > 0.0f ? state->row_height : 1.0f;
    /* The column opens with its entry row centered; focus keeps the
     * focused row in view after that. */
    if (!state->centered && state->props.preferred < state->props.count) {
        const float top = (float)state->props.preferred * h;
        (void)Focal_ScrollView_scrollToID(state->scroll_id,
            top - (view.viewport.height - h) / 2.0f, 1, (uint32_t)now_ms);
        state->centered = 1;
        Focal_relayout(state);
        return 0;
    }
    const struct Focal_Rows rows = rows_of(state);
    const struct Focal_RowRange shown =
        Focal_Rows_in(&rows, view.offset, view.offset + view.viewport.height);
    if (shown.first < state->first_row || shown.end > state->end_row) Focal_relayout(state);
    return 0;
}

/* ---- Input ------------------------------------------------------------- */

static int metrics(const struct adjustment_state *state, struct Focal_ScrollMetrics *out)
{
    return Focal_ScrollView_metrics(state->scroll_id, out);
}

/* A tap below the last row. */
static int tap(void *context, const struct Focal_Gesture *gesture)
{
    struct adjustment_state *state = context;
    struct Focal_ScrollMetrics view;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    const float below = metrics(state, &view) ?
        gesture->y - view.viewport.y + view.offset - (float)state->props.count * state->row_height : -1.0f;
    if (below >= 0.0f && below < state->props.footer_height && state->props.delegate &&
        state->props.delegate->footer_tapped)
        state->props.delegate->footer_tapped(state->props.context);
    return 1;
}

/* The row whose layer is `member`, or ADJUSTMENT_NONE. */
static uint32_t row_of(const struct adjustment_state *state, uint32_t member)
{
    for (uint32_t i = state->first_row; i < state->end_row; ++i)
        if (row_member(state->list_id, i) == member) return i;
    return ADJUSTMENT_NONE;
}

static void step(struct adjustment_state *state, uint32_t index, int delta)
{
    struct Focal_AdjustmentRow row;
    if (read_row(state, index, &row)) request(state, index, (int)row.current + delta);
}

/* LEFT, RIGHT and the dial step the focused row; UP and DOWN move focus,
 * holding at the ends; OK opens a choice row's list or accepts. */
static int on_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    struct adjustment_state *state = context;
    const struct Focal_AdjustmentDelegate *delegate = state->props.delegate;
    const uint32_t index = row_of(state, member);
    struct Focal_AdjustmentRow row;
    if (index == ADJUSTMENT_NONE) return 0;
    switch (event->kind) {
    case FOCAL_MOVE:
        if (event->direction != FOCAL_LEFT && event->direction != FOCAL_RIGHT) return 0;
        step(state, index, event->direction == FOCAL_LEFT ? -1 : 1);
        return 1;
    case FOCAL_ADJUST:
        step(state, index, event->amount);
        return 1;
    case FOCAL_ACTIVATE:
        if (delegate && delegate->open && read_row(state, index, &row) &&
            row.kind == FOCAL_ADJUSTMENT_CHOICES)
            delegate->open(state->props.context, index);
        else if (delegate && delegate->accept)
            delegate->accept(state->props.context);
        return 1;
    case FOCAL_BACK:
        if (delegate && delegate->cancel) delegate->cancel(state->props.context);
        return 1;
    default:
        return 0;
    }
}

static int hold_edge(void *context, uint8_t direction)
{
    (void)context;
    (void)direction;
    return 1;
}

static void on_focus(void *context, uint32_t member)
{
    struct adjustment_state *state = context;
    const uint32_t index = row_of(state, member);
    if (index == ADJUSTMENT_NONE) return;
    if (state->props.delegate && state->props.delegate->focused)
        state->props.delegate->focused(state->props.context, index);
    Focal_relayout(state);
}

/* ---- The list ---------------------------------------------------------- */

void Focal_AdjustmentList(struct Focal_AdjustmentListProps props)
{
    FOCAL_COMPONENT(AdjustmentList) {
        struct adjustment_state *state = FOCAL_STATE(struct adjustment_state);
        const struct Focal_Theme *theme = Focal_theme();
        if (!state || !theme || !props.source) return;
        state->props = props;
        state->style = theme->adjustment;
        state->dial_style = theme->dial;
        state->row_height = Focal_Row_height(theme, Focal_screenSize().height);
        state->width = props.width > 0.0f ? props.width : (float)state->style.width;
        state->control_width = state->width - state->style.icon_column - 1.0f -
            state->style.line_right;
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("list");
        const Clay_ElementId scroll = {.id = scroll_of(id.id)};
        state->scroll_id = scroll.id;
        const struct Focal_FocusGroupProps group = {
            .preferred = props.preferred < props.count ? row_member(id.id, props.preferred) : 0,
            .takes_focus = props.preferred != FOCAL_ADJUSTMENT_NO_ROW,
            .on_event = on_event, .on_focus = on_focus, .leave = hold_edge, .context = state,
        };
        const struct Focal_ScrollViewStyle scroll_style = {.focus_margin = state->row_height / 2.0f};
        const struct Focal_Material column = Focal_Material_surface(theme->material, FOCAL_SURFACE_COLUMN);
        state->list_id = id.id;
        CLAY(FOCAL_ID("frame"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(state->width), CLAY_SIZING_GROW(0)}},
        }) {
            CLAY(FOCAL_ID("panel"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                FOCAL_MATERIAL_FILL(column),
                .border = column.edge,
            }) {
                if (props.title && props.title[0]) {
                    const unsigned int length = strlen(props.title);
                    char *title = Focal_layoutText(length + 1u);
                    if (title) {
                        memcpy(title, props.title, length + 1u);
                        Focal_Material_textCase(theme->material, title);
                    }
                    CLAY(FOCAL_ID("title"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                                   .padding = {.left = 12, .right = 12},
                                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                        .clip = {.horizontal = true},
                    }) {
                        if (title) CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = title}),
                                             text_config(theme->title_text_size, theme->title_text, 0));
                    }
                }
                struct Focal_ScrollView *view = Focal_ScrollView_open(scroll, &scroll_style,
                    (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
                if (view) {
                    wanted_rows(state, view, &state->first_row, &state->end_row);
                    FOCAL_LAYER(FOCAL_ID("rows"),
                        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                              CLAY_SIZING_FIXED((float)props.count * state->row_height +
                                                  (props.footer ? props.footer_height : 0.0f))},
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
                        .interactive = true) {
                        /* The rows are the list's focus group, named by its id. */
                        FOCAL_FOCUS_GROUP(id, &group, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                                          .layoutDirection = CLAY_TOP_TO_BOTTOM) {
                            CLAY(FOCAL_ID("above"), {
                                .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                    CLAY_SIZING_FIXED((float)state->first_row * state->row_height)}},
                            }) {}
                            struct adjustment_group group = {0};
                            for (uint32_t i = state->first_row; i < state->end_row; ++i)
                                row_view(state, i, &group);
                            if (props.footer && state->end_row == props.count)
                                CLAY(FOCAL_ID("footer"), {
                                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                          CLAY_SIZING_FIXED(props.footer_height)}},
                                }) { props.footer(props.context); }
                        }
                    }
                    Focal_ScrollView_observe(view, FOCAL_ID("rows").id);
                    Focal_own(FOCAL_ID("rows").id, 0, 0, place_rows, state);
                    (void)Focal_Gesture_attach(FOCAL_ID("rows").id, FOCAL_GESTURE_TAP, 0, tap, state);
                    Focal_ScrollView_close();
                }
            }
        }
    }
}
