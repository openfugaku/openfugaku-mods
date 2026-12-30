#include "GridView.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_ui.h"

/* The grid's tiles are a focus group's members (focal_focus.h): the focus
 * engine moves focus between them and draws the focused one, and the
 * delegate hears where focus went and which tile was chosen. */
struct grid_view {
    struct Focal_Grid grid;
    struct Focal_GridViewSource source;
    struct Focal_GridViewDelegate delegate;
    void *context;
    unsigned int count;
    uint32_t group;
    uint32_t focus_serial;
    uint8_t focus_serial_valid;
};

static int can_focus(const struct grid_view *view, unsigned int index)
{
    return index < view->count && (!view->source.can_focus ||
        view->source.can_focus(view->context, index));
}

static int focusable(const void *context, uint32_t index)
{
    return can_focus(context, index);
}

static unsigned int index_of(const struct grid_view *view, uint32_t member)
{
    for (unsigned int i = 0; i < view->count; ++i)
        if (Focal_Grid_member(view->group, i) == member) return i;
    return UINT32_MAX;
}

/* The tile focus starts at: `index`, or the next one after it that can take
 * focus. */
static uint32_t entry_member(const struct grid_view *view, unsigned int index)
{
    if (!view->count) return 0;
    if (can_focus(view, index)) return Focal_Grid_member(view->group, index);
    const unsigned int from = index < view->count ? index : view->count - 1u;
    for (unsigned int tried = 1; tried <= view->count; ++tried) {
        const unsigned int candidate = (from + tried) % view->count;
        if (can_focus(view, candidate)) return Focal_Grid_member(view->group, candidate);
    }
    return 0;
}

static void focused(void *context, uint32_t member)
{
    struct grid_view *view = context;
    const unsigned int index = index_of(view, member);
    if (index < view->count && view->delegate.focused)
        view->delegate.focused(view->context, index);
    Focal_relayout(view);
}

static void selected(void *context, uint32_t member)
{
    struct grid_view *view = context;
    const unsigned int index = index_of(view, member);
    if (index < view->count && view->delegate.selected)
        view->delegate.selected(view->context, index);
}

static int on_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    struct grid_view *view = context;
    (void)member;
    if (event->kind != FOCAL_BACK) return 0;
    if (view->delegate.cancelled) view->delegate.cancelled(view->context);
    return 1;
}

static int hold_edge(void *context, uint8_t direction)
{
    (void)context;
    (void)direction;
    return 1;
}

static void tile(void *context, unsigned int index, int focused)
{
    struct grid_view *view = context;
    if (view->source.tile) view->source.tile(view->context, index, focused);
}

void Focal_GridView(struct Focal_GridViewProps props)
{
    FOCAL_COMPONENT(GridView) {
        struct grid_view *view = FOCAL_STATE(struct grid_view);
        if (!view || !props.grid || !props.source) return;
        const Clay_ElementId grid = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("grid");
        view->grid = *props.grid;
        view->source = *props.source;
        view->delegate = props.delegate ? *props.delegate :
            (struct Focal_GridViewDelegate){0};
        view->context = props.context;
        view->count = props.count;
        view->group = grid.id;
        const uint32_t entry = entry_member(view, props.focus.index);
        /* A new focus request sends focus to its tile. */
        if (!view->focus_serial_valid || view->focus_serial != props.focus.serial) {
            if (view->focus_serial_valid && entry) Focal_focus(grid.id, entry);
            view->focus_serial = props.focus.serial;
            view->focus_serial_valid = 1;
        }
        /* Rows flow: LEFT and RIGHT go on through the tiles in order, and
         * wrap; UP and DOWN wrap within a column; the dial steps in order. */
        const struct Focal_FocusGroupProps group = {
            .preferred = entry, .takes_focus = 1, .flows = 1, .wraps = 1,
            .dial = FOCAL_FOCUS_DIAL_ORDER, .tap_focuses_first = 1,
            .on_focus = focused, .on_select = selected, .on_event = on_event,
            .leave = hold_edge, .context = view,
        };
        const struct Focal_FocusGroup *focus = Focal_FocusGroup_open(grid, &group,
            (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
        /* The tile whose choices are open above the grid stays focused. */
        FOCAL_GRID(
            .grid = &view->grid,
            .count = view->count,
            .focus_group = grid.id,
            .focused_member = focus ? Focal_FocusGroup_current(focus) : 0,
            .focusable = focusable,
            .tile = tile,
            .context = view,
        );
        Focal_FocusGroup_close();
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Move focus across a quick menu",
              .description = "Arrow keys or taps move the highlight between tiles in a quick menu.", .height = 235) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_Grid grid = {
            FOCAL_QUICK_MENU_GRID_LAYOUT, .coordinates = 1,
        };
        static const struct Focal_GridViewSource source = {.tile = preview_icon_tile};
        FOCAL_GRID_VIEW(.grid = &grid, .count = 8, .source = &source, .context = (void *)&grid,
                        .focus = {.index = 1, .serial = 1});
    }
}
#endif
