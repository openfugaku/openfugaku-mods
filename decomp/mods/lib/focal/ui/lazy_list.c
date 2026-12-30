/* The lazy list component; the contract is in include/focal_lazy_list.h. */
#include "focal_lazy_list.h"
#include "ui_internal.h"
#include "lazy_list_internal.h"

#include <string.h>

enum { REKEY_NONE, REKEY_VISIBLE, REKEY_ALL };

volatile unsigned int Focal_LazyList_checkKeys, Focal_LazyList_staleKeys;

static struct Focal_LazyList *lazy_list_for_id(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    struct Focal_LazyList *list = ui->lazy_lists;
    while (list && list->id != id) list = list->next;
    return list;
}

static void lazy_list_cleanup(void *state)
{
    struct Focal_LazyList *list = state;
    struct Focal_LazyList **link = &Focal_current()->lazy_lists;
    while (*link && *link != list) link = &(*link)->next;
    if (*link) *link = list->next;
}

/* The list declared last is first: an id finds that one. */
static void lazy_list_register(struct Focal_LazyList *list)
{
    struct Focal_UI *ui = Focal_current();
    lazy_list_cleanup(list);
    list->next = ui->lazy_lists;
    ui->lazy_lists = list;
}

/* The list's rows as the row window sees them. */
static struct Focal_Rows rows_of(const struct Focal_LazyList *list)
{
    const struct Focal_LazyListProps *p = &list->props;
    return (struct Focal_Rows){p->count, list->row_length, p->row_offset, p->context};
}

float Focal__LazyList_rowOffset(const struct Focal_LazyList *list, uint32_t index)
{
    const struct Focal_Rows rows = rows_of(list);
    return Focal_Rows_offset(&rows, index);
}

static float row_extent(const struct Focal_LazyList *list, uint32_t index)
{
    const struct Focal_Rows rows = rows_of(list);
    return Focal_Rows_extent(&rows, index);
}

static uint32_t row_at(const struct Focal_LazyList *list, float position)
{
    const struct Focal_Rows rows = rows_of(list);
    return Focal_Rows_at(&rows, position);
}

/* The rows that [start, end) of the list's coordinates touch. */
static struct Focal_RowRange rows_in(const struct Focal_LazyList *list, float start, float end)
{
    const struct Focal_Rows rows = rows_of(list);
    return Focal_Rows_in(&rows, start, end);
}

/* Rows run along the enclosing scroll view's axis. */
static int horizontal(const struct Focal_LazyList *list)
{
    return list->view && list->view->style.horizontal;
}

/* The list layer's start in its scroll view's content coordinates. */
static float list_start(const struct Focal_UI *ui, const struct Focal_LazyList *list,
                        uint16_t index)
{
    const struct Focal_LayerTree *tree = ui->tree;
    float start = 0.0f;
    while (index != FOCAL_LAYER_NONE && index < tree->count &&
           (!list->view || tree->layers[index].model.id != list->view->content_id)) {
        start += horizontal(list) ?
            tree->layers[index].model.frame_x + tree->layers[index].model.position_x :
            tree->layers[index].model.frame_y + tree->layers[index].model.position_y;
        index = tree->layers[index].model.parent;
    }
    return start;
}

/* Place a row-sized layer `at` along the axis, spanning the list's breadth. */
static void set_row_frame(struct Focal_LayerTree *tree, const struct Focal_LazyList *list,
                          uint16_t layer, float at, float breadth, float extent)
{
    if (horizontal(list)) Focal_Layer_setFrame(tree, layer, at, 0.0f, extent, breadth);
    else Focal_Layer_setFrame(tree, layer, 0.0f, at, breadth, extent);
}

static void remove_cell(struct Focal_UI *ui, const struct Focal_LazyList *list,
                        uint32_t row)
{
    uint16_t cell = Focal_Layer_find(ui->tree, Focal_LazyList_cellID(list->id, row));
    if (cell != FOCAL_LAYER_NONE) Focal_Layer_remove(ui->tree, cell);
}

/* Remove the cells of `cells` outside `kept`. */
static void remove_cells(struct Focal_UI *ui, const struct Focal_LazyList *list,
                         struct Focal_RowRange cells, struct Focal_RowRange kept)
{
    for (uint32_t row = cells.first; row < cells.end; ++row)
        if (!Focal_RowRange_has(kept, row)) remove_cell(ui, list, row);
}

static void highlight_cell(const struct Focal_LazyList *list, uint32_t row,
                           enum Focal_LazyRowFocus focus)
{
    const struct Focal_LazyListProps *props = &list->props;
    if (props->row_focus && row < props->count)
        props->row_focus(props->context, Focal_LazyList_cellID(list->id, row), focus);
}

static void host_cell(struct Focal_UI *ui, const struct Focal_LazyList *list,
                      uint16_t host, uint32_t row, float breadth)
{
    const struct Focal_LazyListProps *p = &list->props;
    const int across = horizontal(list);
    float extent = row_extent(list, row);
    float width = across ? extent : breadth;
    float height = across ? breadth : extent;
    struct Focal_LazyRow props = {p->context, row, width, height};
    uint32_t key = p->row_key ? p->row_key(p->context, row) : 0;
    uint16_t cell = Focal_LayerLayout_host(&ui->layout, host,
                                          Focal_LazyList_cellID(list->id, row), key,
                                          width, height, p->row, &props);
    if (cell == FOCAL_LAYER_NONE) {
        ui->error = 1;
        ui->error_name = "Focal_LazyList.cell";
        return;
    }
    set_row_frame(ui->tree, list, cell, Focal__LazyList_rowOffset(list, row), breadth, extent);
    if (row != list->highlighted)
        highlight_cell(list, row, FOCAL_LAZY_ROW_UNSELECTED);
    if (p->paging && list->view) p->paging->show(ui, list, cell, row);
}

/* A deferred key check can reuse a cell checked in the visible pass
 * while its layout memo and size still hold. */
static int cell_layout_current(const struct Focal_UI *ui, const struct Focal_LazyList *list,
                               uint32_t row, float breadth)
{
    const uint32_t id = Focal_LazyList_cellID(list->id, row);
    const uint16_t cell = Focal_Layer_find(ui->tree, id);
    if (cell == FOCAL_LAYER_NONE || ui->layout.roots[cell].id != id) return 0;
    const struct Focal_Layer *layer = &ui->tree->layers[cell];
    const float extent = row_extent(list, row);
    const float offset = Focal__LazyList_rowOffset(list, row);
    return horizontal(list) ?
        layer->model.frame_x == offset && layer->model.width == extent && layer->model.height == breadth :
        layer->model.frame_y == offset && layer->model.width == breadth && layer->model.height == extent;
}

/* Rows built ahead on each side: about a screen in a scroll view. */
static uint32_t ahead_rows(const struct Focal_LazyList *list, float length)
{
    if (!list->view || !(list->view->viewport_length > 0.0f)) return 1;
    return (uint32_t)(list->view->viewport_length / length) + 1u;
}

static void focus_row(struct Focal_UI *ui, struct Focal_LazyList *list,
                      uint16_t host, uint32_t index, uint32_t now_ms);

static void focus_row_showing(struct Focal_UI *ui, struct Focal_LazyList *list,
                              uint16_t host, uint32_t index, uint32_t first,
                              uint32_t end, int immediate, uint32_t now_ms);
static void shown_extent(const struct Focal_LazyList *list, float start, uint32_t first,
                         uint32_t end, float *from, float *to);
static void reveal(struct Focal_LazyList *list, float start, float from,
                   float to, float margin, int immediate, uint32_t now_ms);
static int32_t next_focusable(const struct Focal_LazyListProps *props,
                              uint32_t from, int step);

static void trim(struct Focal_LazyList *list)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    uint16_t host = Focal_Layer_find(ui->tree, list->id);
    const struct Focal_RowRange cells = {list->first_cell, list->first_cell + list->cell_count};
    struct Focal_RowRange visible = cells;
    if (host == FOCAL_LAYER_NONE || !list->view || !(list->row_length > 0.0f)) return;
    struct Focal_ScrollWindow w = Focal_ScrollView_window(list->view);
    float start = list_start(ui, list, host);
    visible = rows_in(list, w.visible_start - start, w.visible_end - start);
    if (visible.first < cells.first) visible.first = cells.first;
    if (visible.end > cells.end) visible.end = cells.end;
    if (visible.first >= visible.end) visible.first = visible.end = cells.first;
    remove_cells(ui, list, cells, visible);
    list->first_cell = visible.first;
    list->cell_count = visible.end - visible.first;
}

/* Use the reveal's own target so a single step rests exactly where the
 * animated move would end, even when it interrupts another step. */
static void finish_reveal(struct Focal_LazyList *list, uint32_t now_ms)
{
    if (list->view && list->view->physics.phase == FOCAL_SCROLL_FOCUS)
        Focal_ScrollView_scrollTo(list->view, list->view->physics.target, 1, now_ms);
}

/* Select the focused row in view: its reveal ends at once, so what the
 * selection opens anchors where the row rests. A row already on screen
 * stays where it is: selection keeps no margin. */
static void select_focused(struct Focal_UI *ui, struct Focal_LazyList *list,
                           uint16_t host, uint32_t now_ms)
{
    const struct Focal_LazyListProps *p = &list->props;
    focus_row_showing(ui, list, host, list->focused, list->focused,
                      list->focused + 1u, 1, now_ms);
    p->on_select(p->context, list->focused);
}

void Focal__trimLazyLists(struct Focal_UI *ui, uint16_t subtree)
{
    if (!ui || subtree >= ui->tree->count) return;
    const struct Focal_LayerTree *tree = ui->tree;
    for (struct Focal_LazyList *list = ui->lazy_lists; list; list = list->next) {
        uint16_t layer = Focal_Layer_find(ui->tree, list->id);
        while (layer != FOCAL_LAYER_NONE && layer < tree->count && layer != subtree)
            layer = tree->layers[layer].model.parent;
        if (layer == subtree) trim(list);
    }
}

/* No row has focus: the decoration goes with it. */
static void remove_decoration(struct Focal_UI *ui, struct Focal_LazyList *list)
{
    if (!list->decorated) return;
    list->decorated = 0;
    const uint16_t bar = Focal_Layer_find(ui->tree, Focal_LazyList_decorationID(list->id));
    if (bar != FOCAL_LAYER_NONE) Focal_Layer_remove(ui->tree, bar);
}

/* The rows changed length, as they do when the camera switches to a display of
 * another height. The offset counted rows of the old length: show the same
 * first row whole at the new one, and the focused row if it was on screen. */
static void keep_rows(struct Focal_UI *ui, struct Focal_LazyList *list, uint16_t host,
                      uint32_t now_ms)
{
    const struct Focal_LazyListProps *p = &list->props;
    const struct Focal_LazyRows was = list->rows;
    struct Focal_ScrollView *view = list->view;
    if (!view || !(view->viewport_length > 0.0f) || p->paging || p->centered_focus ||
        view->physics.phase == FOCAL_SCROLL_DRAG || view->physics.phase == FOCAL_SCROLL_SCRUB ||
        was.resting_first >= was.resting_end || was.resting_first >= p->count) return;
    const float start = list_start(ui, list, host);
    Focal_ScrollView_scrollTo(view, was.resting_first ?
        start + Focal__LazyList_rowOffset(list, was.resting_first) : 0.0f, 1, now_ms);
    if (list->focused >= was.resting_first && list->focused < was.resting_end &&
        list->focused < p->count) {
        const float from = start + Focal__LazyList_rowOffset(list, list->focused);
        reveal(list, start, from, from + row_extent(list, list->focused), p->focus_margin, 1, now_ms);
        finish_reveal(list, now_ms);
    }
}

/* A paged list's viewport changed, as when the eye sensor moves an open menu to
 * a display of another height. Its view kept the old offset within the old
 * length, which ends short of the last pages: once the list is declared for
 * the new viewport, the page that holds the focused row starts at the top. */
static void turn_to_viewport(struct Focal_UI *ui, struct Focal_LazyList *list, uint16_t host,
                             uint32_t now_ms)
{
    struct Focal_ScrollView *view = list->view;
    const float viewport = view->viewport_length, was = list->turned_viewport;
    if (viewport == was) return;
    list->turned_viewport = viewport;
    if (!(was > 0.0f) || list->focused >= list->props.count ||
        view->physics.phase == FOCAL_SCROLL_DRAG || view->physics.phase == FOCAL_SCROLL_SCRUB) return;
    Focal_ScrollView_scrollTo(view, list_start(ui, list, host) +
        Focal__LazyList_rowOffset(list, list->props.paging->page(list, list->focused).first), 1, now_ms);
}

static void place_cells(void *state, uint16_t host, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_LazyList *list = state;
    const struct Focal_LazyListProps *p = &list->props;
    struct Focal_LayerTree *tree = ui->tree;
    const float breadth = horizontal(list) ? tree->layers[host].model.height : tree->layers[host].model.width;
    const float length = list->row_length;
    const uint32_t count = p->count;
    uint32_t first = list->first_cell, end = list->first_cell + list->cell_count;
    uint32_t row;
    struct Focal_RowRange visible, motion, target, keep;
    float start, center = 0.0f;
    int direction = 0, deferred_rekey = 0;
    int defer_prefetch = !list->cell_count || list->rekey == REKEY_VISIBLE;

    if (!(length > 0.0f) || !count) {
        remove_cells(ui, list, (struct Focal_RowRange){first, end}, (struct Focal_RowRange){0, 0});
        list->first_cell = list->cell_count = 0;
        remove_decoration(ui, list);
        return;
    }
    /* A paged list's length depends on its viewport: declare it again. */
    if (p->paging && list->view) {
#ifndef __arm__
        /* Declared before its view had a viewport (a new view: a tab shown)
         * with the length its page breaks give (list_paging.c): when its
         * first page fills the viewport, that is its length at this
         * viewport, and the pass laid it out right. Another pass would only
         * draw a second frame, and before it the first one's scroll
         * indicator sized for the rows alone. */
        if (!(list->paged_viewport > 0.0f) && list->view->viewport_length > 0.0f &&
            list->paged_first > 0.0f && list->paged_first == list->view->viewport_length)
            list->paged_viewport = list->view->viewport_length;
#endif
        if (list->view->viewport_length != list->paged_viewport) Focal_relayout(list);
        else turn_to_viewport(ui, list, host, (uint32_t)now_ms);
    }
    /* So does a centered list's when each row fills the viewport: at the old
     * length the chosen row could not reach the center. */
    if (p->centered_focus && list->view && p->row_length(p->context, 0) != length)
        Focal_relayout(list);
    const int respaced = list->placed_length > 0.0f && length != list->placed_length;
    list->placed_length = length;
    if (respaced) keep_rows(ui, list, host, (uint32_t)now_ms);
    if (p->focus.serial != list->focus_serial) {
        list->focus_serial = p->focus.serial;
        uint32_t requested = p->focus.index;
        if (requested < count && !Focal__LazyList_focusable(p, requested)) {
            const int32_t next = next_focusable(p, requested, 1);
            requested = next < 0 ? FOCAL_LAZY_NO_FOCUS : (uint32_t)next;
        }
        if (list->view && p->focus.scroll_shift) {
            const struct Focal_ScrollWindow window = Focal_ScrollView_window(list->view);
            Focal_ScrollView_scrollTo(list->view, window.visible_start + p->focus.scroll_shift,
                                      1, (uint32_t)now_ms);
        }
        const int rows_asked = p->focus.reveal_end > p->focus.reveal_first;
        /* A fling still running does not carry past the rows asked for. */
        if (rows_asked && list->view && list->view->physics.phase == FOCAL_SCROLL_FLING)
            Focal_ScrollView_scrollTo(list->view, list->view->physics.offset, 1, (uint32_t)now_ms);
        focus_row_showing(ui, list, host, requested, rows_asked ? p->focus.reveal_first : 0u,
                          rows_asked ? p->focus.reveal_end : 0u, 0, (uint32_t)now_ms);
    }
    start = list_start(ui, list, host);
    if (list->view && list->reveal_initial && list->view->viewport_length > 0.0f) {
        const int centered = p->center_opening || p->centered_focus;
        const int requested = !centered && p->focus.reveal_end > p->focus.reveal_first;
        const float viewport = list->view->viewport_length;
        float from = start + Focal__LazyList_rowOffset(list, list->focused);
        float to = from + row_extent(list, list->focused);
        list->reveal_initial = 0;
        if (requested) shown_extent(list, start, p->focus.reveal_first, p->focus.reveal_end, &from, &to);
        if (p->row_reveal && !centered) {
            /* Whole rows: the opening row's reveal leaves the viewport's top
             * edge on a row boundary (option_list_body's sheet list). */
            reveal(list, start, from, to, p->focus_margin, 0, now_ms);
        } else {
            /* Centered, revealed as a key move reveals it, or showing the
             * requested rows: a row the first screen already shows does not scroll. */
            float offset = centered ? (from + to - viewport) / 2.0f :
                to + (requested ? 0.0f : p->focus_margin) - viewport;
            if (p->paging)
                offset = start + Focal__LazyList_rowOffset(list, p->paging->page(list, list->focused).first);
            if (offset > 0.0f) Focal_ScrollView_scrollTo(list->view, offset, 1, now_ms);
        }
    }
    if (list->view) {
        struct Focal_ScrollWindow w = Focal_ScrollView_window(list->view);
        visible = rows_in(list, w.visible_start - start, w.visible_end - start);
        motion = rows_in(list, w.motion_start - start, w.motion_end - start);
        direction = w.direction;
        center = (w.visible_start + w.visible_end) / 2.0f - start;
        if (p->paging && list->focused < count) p->paging->window(list, &visible, &motion);
    } else {
        visible.first = motion.first = 0;
        visible.end = motion.end = count;
    }

    /* The rows worth keeping: visible, where the motion is headed, and
     * about a screen beyond them in each direction, built ahead one cell per
     * frame toward the motion first. */
    int no_prefetch = p->paging && list->view && (ui->reduced_motion || ui->still_frames);
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    no_prefetch |= p->no_prefetch;
#endif
    target = Focal_RowRange_wanted(visible, motion,
                                   no_prefetch ? 0u : ahead_rows(list, length), count);

    /* The rows this frame needs: the visible ones and, as a key's glide
     * starts, those it brings in, since the draw moves it between frames and
     * may show all of them before the next. */
    struct Focal_RowRange needed = visible;
    if (list->view && list->view->physics.phase == FOCAL_SCROLL_FOCUS) {
        if (motion.first < needed.first) needed.first = motion.first;
        if (motion.end > needed.end) needed.end = motion.end;
    }

    /* A jump may put the old cells inside the new overscan without touching
     * the viewport. Start a new window instead of building the gap now. */
    if (first > needed.end || end < needed.first) {
        remove_cells(ui, list, (struct Focal_RowRange){first, end}, (struct Focal_RowRange){0, 0});
        first = end = needed.first;
        defer_prefetch = 1;
    }
    remove_cells(ui, list, (struct Focal_RowRange){first, end}, target);
    keep.first = first > target.first ? first : target.first;
    keep.end = end < target.end ? end : target.end;
    if (respaced) {
        /* A cell off screen stands where its row used to be, over a visible one. */
        struct Focal_RowRange shown = {keep.first > visible.first ? keep.first : visible.first,
                                       keep.end < visible.end ? keep.end : visible.end};
        if (shown.first > shown.end) shown.first = shown.end = visible.first;
        remove_cells(ui, list, keep, shown);
        keep = shown;
        defer_prefetch = 1;
    }
    if (keep.first >= keep.end) keep.first = keep.end = needed.first;

    /* A recycled cell's position stays fixed until the list is declared
     * again. Only cells revealed after a width change may still be stale. */
    const int resized = breadth != list->placed_breadth;
    list->placed_breadth = breadth;
    /* Every needed row now, and the rows between them and the kept cells. */
    first = keep.first < needed.first ? keep.first : needed.first;
    end = keep.end > needed.end ? keep.end : needed.end;
    for (row = first; row < end; ++row) {
        const int kept = Focal_RowRange_has(keep, row);
        if (list->rekey == REKEY_VISIBLE && kept &&
            !Focal_RowRange_has(needed, row)) {
            deferred_rekey = 1;
            continue;
        }
        if (list->rekey == REKEY_ALL && kept &&
            Focal_RowRange_has((struct Focal_RowRange){list->rows.visible_first, list->rows.visible_end}, row) &&
            cell_layout_current(ui, list, row, breadth)) continue;
        /* A cell whose layout was invalidated (its text was measured with
         * estimated advances) is laid out again even where it already sits. */
        if (list->rekey || !kept ||
            (Focal_RowRange_has(needed, row) &&
             (resized || !cell_layout_current(ui, list, row, breadth))))
            host_cell(ui, list, host, row, breadth);
        else if (list->revalidate && Focal_LazyList_checkKeys && p->row_key &&
                 Focal_RowRange_has(visible, row)) {
            const uint16_t cell = Focal_Layer_find(ui->tree, Focal_LazyList_cellID(list->id, row));
            if (cell != FOCAL_LAYER_NONE &&
                ui->layout.roots[cell].revision != p->row_key(p->context, row))
                ++Focal_LazyList_staleKeys;
        }
    }
    list->rekey = deferred_rekey ? REKEY_ALL : REKEY_NONE;
    list->revalidate = 0;

    /* A frame opening the viewport or moving a retained highlight needs
     * its visible cells first. The next frame can prepare offscreen rows. */
    if (p->row_focus && list->highlighted !=
        (list->pressed ? list->pressed - 1u : list->focused)) defer_prefetch = 1;
    if (defer_prefetch) {
        if (deferred_rekey || first > target.first || end < target.end)
            Focal_setNeedsPlaceNextFrame(host);
    } else if (end < target.end && (direction >= 0 || first <= target.first)) {
        host_cell(ui, list, host, end++, breadth);
    } else if (first > target.first) {
        host_cell(ui, list, host, --first, breadth);
    }
    list->first_cell = first;
    list->cell_count = end - first;
    if (p->paging && list->view) p->paging->fade(ui, list, start);
    /* One row ahead per frame until the rows worth keeping are built. */
    if (!defer_prefetch && (first > target.first || end < target.end))
        Focal_setNeedsPlaceNextFrame(host);

    /* Only the user's pan chooses a value. Layout and model updates also move
     * the center, at rest or in a bounce, while keeping the current choice. */
    if (p->centered_focus && list->view &&
        list->view->physics.phase != FOCAL_SCROLL_FOCUS &&
        (Focal_ScrollView_takeSettledPan(list->view) ||
         (!p->settle_pan && list->view->pan_pending))) {
        uint32_t row_at_center = row_at(list, center);
        if (row_at_center == count) row_at_center = count - 1u;
        if (row_at_center != list->focused) {
            list->focused = row_at_center;
            if (p->on_focus) p->on_focus(p->context, row_at_center);
        }
    }
    /* At rest the list centres the chosen row, whether or not this frame
     * chose it: a layout offset re-centres without choosing a value. */
    if (p->centered_focus && list->view &&
        list->view->physics.phase == FOCAL_SCROLL_REST && list->focused < count) {
        float row_start = start + Focal__LazyList_rowOffset(list, list->focused);
        const float extent = row_extent(list, list->focused);
        float offset = row_start + extent / 2.0f - list->view->viewport_length / 2.0f;
        float delta = offset - list->view->physics.offset;
        /* The view places the list again as its offset moves. */
        if (delta > 0.5f || delta < -0.5f)
            Focal_ScrollView_center(list->view, row_start, row_start + extent, now_ms);
    }
    if (list->view) {
        struct Focal_LazyRows rows = {visible.first, visible.end, motion.first, motion.end, 0,
                                     list->view->pan_pending == FOCAL_PAN_FINGER};
        rows.resting_changed = motion.first != list->rows.resting_first ||
            motion.end != list->rows.resting_end;
        if (rows.resting_changed || visible.first != list->rows.visible_first ||
            visible.end != list->rows.visible_end) {
            list->rows = rows;
            if (p->on_rows) p->on_rows(p->context, &rows);
        }
    }
    if (p->row_focus) {
        const uint32_t row = list->pressed ? list->pressed - 1u : list->focused;
        const enum Focal_LazyRowFocus focus = Focal_focused(list->id) ?
            FOCAL_LAZY_ROW_ACTIVE : FOCAL_LAZY_ROW_INACTIVE;
        if (row != list->highlighted) {
            highlight_cell(list, list->highlighted, FOCAL_LAZY_ROW_UNSELECTED);
            list->highlighted = row;
        }
        highlight_cell(list, row, focus);
    }
    if (p->focus_decoration && (list->pressed || list->focused < p->count)) {
        const uint32_t row = list->pressed ? list->pressed - 1u : list->focused;
        const float extent = row_extent(list, row);
        struct Focal_LazyDecoration decoration = {p, (uint8_t)Focal_focused(list->id)};
        uint16_t bar = Focal_LayerLayout_host(&ui->layout, host,
                                             Focal_LazyList_decorationID(list->id),
                                             (p->focus_decoration_revision << 1) | decoration.focused,
                                             horizontal(list) ? extent : breadth,
                                             horizontal(list) ? breadth : extent,
                                             p->focus_decoration, &decoration);
        if (bar == FOCAL_LAYER_NONE) {
            ui->error = 1;
            ui->error_name = "Focal_LazyList.decoration";
        } else {
            list->decorated = 1;
            /* A pressed row shows the decoration until the finger lifts. A
             * centered one stands where the scroll comes to rest, pinned
             * there on screen while the draw moves the rows under it. */
            float at = Focal__LazyList_rowOffset(list, row);
            if (p->centered_focus && list->view)
                at = Focal_ScrollPhysics_projectedRestOffset(&list->view->physics) - start +
                    (float)(int)((list->view->viewport_length - extent) / 2.0f + 0.5f);
            if (tree->layers[host].model.first_child != bar)
                Focal_Layer_move(tree, bar, host, FOCAL_LAYER_NONE);
            set_row_frame(tree, list, bar, at, breadth, extent);
            if (p->centered_focus && list->view) {
                Focal_Layer_setPosition(tree, bar, 0.0f, 0.0f);
                Focal_ScrollView_pin(list->view, Focal_LazyList_decorationID(list->id));
            }
        }
    } else {
        remove_decoration(ui, list);
    }
}

/* Placement runs outside the declaring pass; the cells lay out with the
 * theme the list was declared with. */
static int place(void *state, uint16_t host, double now_ms)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_LazyList *list = state;
    const void *environment = ui->layout.environment;
    ui->layout.environment = list->environment;
    place_cells(state, host, now_ms);
    ui->layout.environment = environment;
    return 0;
}

/* The extent rows first..end - 1 show, from the list's start `start`, cut to
 * one viewport: the list's ends show its padding with its first and last rows. */
static void shown_extent(const struct Focal_LazyList *list, float start, uint32_t first,
                         uint32_t end, float *from, float *to)
{
    const float content = list->view->content_length > 0.0f ? list->view->content_length :
        start + Focal__LazyList_rowOffset(list, list->props.count);
    *from = first ? start + Focal__LazyList_rowOffset(list, first) : 0.0f;
    *to = end >= list->props.count ? content : start + Focal__LazyList_rowOffset(list, end);
    if (*to - *from > list->view->viewport_length) *to = *from + list->view->viewport_length;
}

/* `value` rounded to a multiple of `length` at or beyond it (`up`) or at or
 * below it. */
static float row_boundary(float value, float length, int up)
{
    const float rows = value / length;
    int count = (int)rows;
    if (up ? (float)count < rows : (float)count > rows) count += up ? 1 : -1;
    return (float)count * length;
}

/* Show [from, to] with `margin` around it; with row_reveal, at the least offset on a row boundary that shows
 * [from, to] with `margin` below it, never past the item's own top. A sheet's
 * list keeps its rows on the viewport's grid, so the row at the top edge is
 * whole. */
static void reveal(struct Focal_LazyList *list, float start, float from,
                   float to, float margin, int immediate, uint32_t now_ms)
{
    const float length = list->props.row_reveal ? list->row_length : 0.0f;
    const float viewport = list->view->viewport_length;
    /* Where the view comes to rest: a move during a reveal retargets from
     * the reveal's end, as the smooth reveal does. */
    const float rest = Focal_ScrollPhysics_projectedRestOffset(&list->view->physics);
    float offset;
    if (!(length > 0.0f) || !(viewport > 0.0f)) {
        Focal_ScrollView_reveal(list->view, from, to, margin, now_ms);
        return;
    }
    /* A row already wholly on screen stays where it is. */
    if (to + margin - viewport <= rest && rest <= from) return;
    if (to + margin - viewport > rest) {
        float least = to + margin - viewport;
        if (least < 0.0f) least = 0.0f;
        offset = start + row_boundary(least - start, length, 1);
    } else {
        offset = start + row_boundary(from - start, length, 0);
    }
    if (offset > from) offset = from;
    if (offset < 0.0f) offset = 0.0f;
    Focal_ScrollView_scrollTo(list->view, offset, immediate, now_ms);
}

/* Focus row `index` and show rows first..end - 1 (all of them when they fit,
 * otherwise from the first), or, with no rows to show, the focused row and
 * the focus margin. */
static void focus_row_showing(struct Focal_UI *ui, struct Focal_LazyList *list,
                              uint16_t host, uint32_t index, uint32_t first,
                              uint32_t end, int immediate, uint32_t now_ms)
{
    const struct Focal_LazyListProps *p = &list->props;
    float start;
    if (index >= p->count) {
        /* No row: the list keeps no focus and draws no decoration. Rows it
         * was asked to show still come into view. */
        if (list->focused != FOCAL_LAZY_NO_FOCUS) {
            list->focused = FOCAL_LAZY_NO_FOCUS;
            Focal_setNeedsPlace(host);
        }
        if (end > first && list->view) {
            float from, to;
            start = list_start(ui, list, host);
            shown_extent(list, start, first, end, &from, &to);
            reveal(list, start, from, to, 0.0f, immediate, now_ms);
        }
        if (immediate) finish_reveal(list, now_ms);
        return;
    }
    if (index != list->focused) {
        list->focused = index;
        if (p->on_focus) p->on_focus(p->context, index);
    }
    if (end <= first && p->reveal_first) {
        first = p->reveal_first(p->context, index);
        if (first < index) end = index + 1u;
    }
    if (list->view) {
        start = list_start(ui, list, host);
        /* An immediate move rests on its rows: a fling does not carry on. */
        if (immediate && list->view->physics.phase == FOCAL_SCROLL_FLING)
            Focal_ScrollView_scrollTo(list->view, list->view->physics.offset, 1, now_ms);
        if (p->paging) {
            Focal_ScrollView_scrollTo(list->view, start +
                                          Focal__LazyList_rowOffset(list, p->paging->page(list, index).first),
                                      immediate, now_ms);
        } else if (p->centered_focus) {
            start += Focal__LazyList_rowOffset(list, index);
            const float extent = row_extent(list, index);
            /* Starting a spring and then snapping it still queues a frame on
             * the camera's UI task. Place an immediate step directly. */
            if (immediate)
                Focal_ScrollView_scrollTo(list->view,
                    start + (extent - list->view->viewport_length) / 2.0f, 1, now_ms);
            else
                Focal_ScrollView_center(list->view, start, start + extent, now_ms);
        } else if (end > first) {
            float from, to;
            shown_extent(list, start, first, end, &from, &to);
            reveal(list, start, from, to, 0.0f, immediate, now_ms);
        } else {
            const float from = start + Focal__LazyList_rowOffset(list, index);
            reveal(list, start, from, from + row_extent(list, index), p->focus_margin,
                   immediate, now_ms);
        }
    }
    if (immediate) finish_reveal(list, now_ms);
    Focal_setNeedsPlace(host);
}

static void focus_row(struct Focal_UI *ui, struct Focal_LazyList *list,
                      uint16_t host, uint32_t index, uint32_t now_ms)
{
    focus_row_showing(ui, list, host, index, 0, 0, 0, now_ms);
}

int Focal__LazyList_focusable(const struct Focal_LazyListProps *p, uint32_t index)
{
    return index < p->count && (!p->can_focus || p->can_focus(p->context, index));
}

/* The next row from `from` that can take focus, `step` rows at a time
 * (+1 or -1), or -1 when none does before the end (or, wrapping, before
 * coming back to `from`). */
static int32_t next_focusable(const struct Focal_LazyListProps *p, uint32_t from,
                              int step)
{
    int32_t row = (int32_t)from;
    uint32_t tried;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    if (p->no_step_from_none && from >= p->count) return -1;
#endif
    for (tried = 0; tried < p->count; ++tried) {
        row += step;
        if (row < 0 || row >= (int32_t)p->count) {
            if (!p->wraps) return -1;
            row = row < 0 ? (int32_t)p->count - 1 : 0;
        }
        if ((uint32_t)row == from) return -1;
        if (Focal__LazyList_focusable(p, (uint32_t)row)) return row;
    }
    return -1;
}

/* The row whose cell holds layer `index`, or -1. */
static int32_t row_of(const struct Focal_UI *ui, const struct Focal_LazyList *list,
                      uint16_t host, uint16_t index)
{
    const struct Focal_LayerTree *tree = ui->tree;
    uint32_t row;
    while (index != FOCAL_LAYER_NONE && index < tree->count &&
           tree->layers[index].model.parent != host)
        index = tree->layers[index].model.parent;
    if (index == FOCAL_LAYER_NONE || index >= tree->count) return -1;
    for (row = list->first_cell; row < list->first_cell + list->cell_count; ++row)
        if (tree->layers[index].model.id == Focal_LazyList_cellID(list->id, row))
            return (int32_t)row;
    return -1;
}

/* keys_resume_on_screen: the first key after a finger scrolled the focused
 * row off screen. Focus moves to the nearest row that is wholly on screen
 * and the key does no more (the playback grids' rule). A key toward the list's start side across its
 * axis leaves the list and passes. Returns 1 when it took the key. */
static int resume_keys(struct Focal_UI *ui, struct Focal_LazyList *list, uint16_t host,
                       const struct Focal_Event *event)
{
    const struct Focal_LazyListProps *p = &list->props;
    float start, from, to, top, bottom;
    int32_t row;
    if (!p->keys_resume_on_screen || !list->view || !list->view->pan_pending || p->centered_focus || p->paging ||
        list->focused >= p->count) return 0;
    if (event->kind != FOCAL_MOVE && event->kind != FOCAL_ADJUST && event->kind != FOCAL_ACTIVATE)
        return 0;
    if (event->kind == FOCAL_MOVE && event->direction == (horizontal(list) ? FOCAL_UP : FOCAL_LEFT)) {
        /* Rows that still coast no longer follow the finger. */
        list->view->pan_pending = FOCAL_PAN_KEY;
        return 0;
    }
    start = list_start(ui, list, host);
    from = list->view->physics.offset;
    to = from + list->view->viewport_length;
    top = start + Focal__LazyList_rowOffset(list, list->focused);
    bottom = top + row_extent(list, list->focused);
    if (top >= from - 0.5f && bottom <= to + 0.5f) return 0;
    const int below = top < from;   /* the focused row is above: take the top row */
    row = (int32_t)row_at(list, (below ? from : to) - start);
    if (row >= (int32_t)p->count) row = (int32_t)p->count - 1;
    for (; row >= 0 && row < (int32_t)p->count; row += below ? 1 : -1) {
        top = start + Focal__LazyList_rowOffset(list, (uint32_t)row);
        bottom = top + row_extent(list, (uint32_t)row);
        if (below ? bottom > to + 0.5f : top < from - 0.5f) return 0;
        if (top < from - 0.5f || bottom > to + 0.5f || !Focal__LazyList_focusable(p, (uint32_t)row)) continue;
        /* The row alone, without margin: the view stays where the finger left
         * it, and a fling still running stops where it is. */
        /* NOLINTNEXTLINE(custom-focal-key-scroll) */
        Focal_ScrollView_scrollTo(list->view, from, 1, event->time_ms);
        focus_row_showing(ui, list, host, (uint32_t)row, (uint32_t)row, (uint32_t)row + 1u, 1,
                          event->time_ms);
        if (p->focus_decoration || p->row_focus) ui->event_placed = 1;
        return 1;
    }
    return 0;
}

static int respond(void *state, uint16_t host,
                   const struct Focal_Event *event)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_LazyList *list = state;
    const struct Focal_LazyListProps *p = &list->props;
    int32_t next;
    if (resume_keys(ui, list, host, event)) return 1;
    if (p->event_first && p->event_first(p->context, host, event)) return 1;
    switch (event->kind) {
    case FOCAL_MOVE: {
        /* Moves along the list's axis. */
        uint8_t back = horizontal(list) ? FOCAL_LEFT : FOCAL_UP;
        uint8_t ahead = horizontal(list) ? FOCAL_RIGHT : FOCAL_DOWN;
        if (event->direction != back && event->direction != ahead) return 0;
        next = next_focusable(p, list->focused, event->direction == ahead ? 1 : -1);
        if (next < 0) return 0;
        break;
    }
    case FOCAL_ADJUST: {
        int steps = event->amount < 0 ? -event->amount : event->amount;
        next = (int32_t)list->focused;
        while (steps--) {
            int32_t step = next_focusable(p, (uint32_t)next, event->amount < 0 ? -1 : 1);
            if (step < 0) break;
            next = step;
        }
        if ((uint32_t)next == list->focused) return 0;
        break;
    }
    case FOCAL_ACTIVATE:
        if (list->focused >= p->count || !p->on_select) return 0;
        /* OK brings the focused row into view, as the arrows do, before
         * what it opens. */
        select_focused(ui, list, host, event->time_ms);
        return 1;
    default:
        return 0;
    }
    focus_row_showing(ui, list, host, (uint32_t)next, 0, 0,
                      0, event->time_ms);
    /* This placement repaints the decoration or the changed rows. */
    if (p->focus_decoration || p->row_focus) ui->event_placed = 1;
    return 1;
}

/* A tap on a row focuses it and selects it (only once it has focus, with
 * tap_focuses_first). */
static int tap(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_LazyList *list = context;
    const struct Focal_LazyListProps *p = &list->props;
    uint16_t host = Focal_Layer_find(ui->tree, list->id);
    int32_t row;
    int had_focus;
    if (host == FOCAL_LAYER_NONE) return 0;
    row = row_of(ui, list, host, gesture->layer);
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return row >= 0 && Focal__LazyList_focusable(p, (uint32_t)row);
    case FOCAL_GESTURE_PRESSED:
        if (row < 0 || !Focal__LazyList_focusable(p, (uint32_t)row) || p->centered_focus) return 0;
        list->pressed = (uint16_t)(row + 1);
        Focal_setNeedsPlace(host);
        return 1;
    case FOCAL_GESTURE_UNPRESSED:
        list->pressed = 0;
        Focal_setNeedsPlace(host);
        return 1;
    case FOCAL_GESTURE_RECOGNIZED:
        list->pressed = 0;
        Focal_setNeedsPlace(host);
        if (row < 0 || !Focal__LazyList_focusable(p, (uint32_t)row)) return 1;
        had_focus = Focal_focused(list->id) && (uint32_t)row == list->focused;
        Focal_focus(list->id, list->id);
        focus_row(ui, list, host, (uint32_t)row, gesture->time_ms);
        if (p->on_select && (had_focus || !p->tap_focuses_first))
            select_focused(ui, list, host, gesture->time_ms);
        return 1;
    default:
        return 0;
    }
}

/* The list's element: `total` long along its axis, as wide as its parent. */
static void declare_element(Clay_ElementId id, int across, float total)
{
    Focal_LayerLayout_openInline(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true,
        .layout = {.sizing = across ?
            (Clay_Sizing){CLAY_SIZING_FIXED(total), CLAY_SIZING_GROW(0)} :
            (Clay_Sizing){CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(total)}}});
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
}

struct Focal_LazyList *Focal_LazyList(Clay_ElementId id,
                                          const struct Focal_LazyListProps *props)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_LazyList *list = 0;
    if (ui) {
        FOCAL_COMPONENT(LazyList) {
            FOCAL_KEYED(id.id) {
                list = FOCAL_STATE(struct Focal_LazyList);
            }
        }
    }
    struct Focal_ScrollView *view = Focal_ScrollView_current();
    float length = props->row_length ? props->row_length(props->context, 0) : 0.0f;
    float row_length = length > 0.0f ? length : 0.0f;
    float total = props->row_offset ? props->row_offset(props->context, props->count) :
        (float)props->count * row_length;
    int across = view && view->style.horizontal;
    if (!list) {
        declare_element(id, across, total);
        return 0;
    }
    if (!list->id) {
        /* A new list: focus starts at the first row from the initial one that
         * can take it, shown at once; with none, no row has focus. */
        int32_t first = props->focus.index < props->count &&
            Focal__LazyList_focusable(props, props->focus.index) ? (int32_t)props->focus.index :
            props->focus.index < props->count ?
            next_focusable(props, props->focus.index, 1) : -1;
        list->focused = first < 0 ? FOCAL_LAZY_NO_FOCUS : (uint32_t)first;
        list->highlighted = FOCAL_LAZY_NO_FOCUS;
        list->reveal_initial = first > 0;
        list->focus_serial = props->focus.serial;
    }
    /* An unchanged revision keeps the rows' keys and a paged list's length. */
    const int unchanged = props->revision && list->id &&
        props->revision == list->props.revision && props->count == list->props.count &&
        list->environment == ui->layout.environment;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    const int prefetch_resumed = list->id && list->props.no_prefetch && !props->no_prefetch;
#else
    const int prefetch_resumed = 0;
#endif
    list->props = *props;
    list->page_end = 0;
    list->id = id.id;
    lazy_list_register(list);
    Focal_onCleanup(list, lazy_list_cleanup);
    list->view = view;
    list->environment = ui->layout.environment;
    Focal_ScrollView_observe(list->view, id.id);
    list->row_length = row_length;
    if (props->paging && view && props->count) {
        if (!unchanged || list->paged_viewport != view->viewport_length)
            list->paged_length = props->paging->length(list);
        if (list->paged_length > total) total = list->paged_length;
        list->paged_viewport = view->viewport_length;
    }
    if (list->focused != FOCAL_LAZY_NO_FOCUS && list->focused >= props->count)
        list->focused = props->count ? props->count - 1 : FOCAL_LAZY_NO_FOCUS;
    if (unchanged) list->revalidate = 1;
    else list->rekey = REKEY_VISIBLE;

    declare_element(id, across, total);
    if (ui) {
        Focal_own(id.id, respond, 0, place, list);
        (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tap, list);
        if (!ui->focus_element) Focal_focus(id.id, id.id);
        if (prefetch_resumed) {
            const uint16_t host = Focal_Layer_find(ui->tree, id.id);
            if (host != FOCAL_LAYER_NONE) Focal_setNeedsPlace(host);
        }
    }
    return list;
}

int Focal_LazyList_focus(uint32_t id, uint32_t index, uint32_t now_ms)
{
    struct Focal_LazyList *list = lazy_list_for_id(id);
    if (!list) return 0;
    struct Focal_UI *ui = Focal_current();
    const uint16_t host = Focal_Layer_find(ui->tree, id);
    if (host != FOCAL_LAYER_NONE)
        focus_row_showing(ui, list, host, index, 0, 0, 0, now_ms);
    return 1;
}

uint32_t Focal_LazyList_focused(uint32_t id, uint32_t absent)
{
    const struct Focal_LazyList *list = lazy_list_for_id(id);
    if (!list) return absent;
    return list->focused < list->props.count ? list->focused : FOCAL_LAZY_NO_FOCUS;
}

uint32_t Focal_FocusRequest_nextSerial(void)
{
    static uint32_t serial;
    if (++serial == 0) ++serial;
    return serial;
}

int Focal_LazyList_focusPending(uint32_t id, uint32_t serial)
{
    if (!Focal_current()) { Focal_contextError(); return 0; }
    const struct Focal_LazyList *list = lazy_list_for_id(id);
    return !list || list->focus_serial != serial;
}

int Focal_LazyList_rows(uint32_t id,
                          struct Focal_LazyRows *rows)
{
    const struct Focal_LazyList *list = lazy_list_for_id(id);
    *rows = list ? list->rows : (struct Focal_LazyRows){0};
    if (!list) return 0;
    rows->resting_changed = 0;
    rows->panned = list->view ? list->view->pan_pending == FOCAL_PAN_FINGER : 0;
    return 1;
}

void Focal_LazyList_trim(uint32_t id)
{
    struct Focal_LazyList *list = lazy_list_for_id(id);
    if (list) trim(list);
}
