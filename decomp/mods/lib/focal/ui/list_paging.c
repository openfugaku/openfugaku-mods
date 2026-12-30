/* Lists that show whole pages; the contract is in include/focal_lazy_list.h.
 * A body whose lists scroll passes no Focal_listPaging and links none of it. */
#include "lazy_list_internal.h"

/* The rows after a page that the viewport would cut off under it. */
static struct Focal_RowRange cut_rows(const struct Focal_LazyList *list,
                                      struct Focal_RowRange page)
{
    const float bottom = Focal__LazyList_rowOffset(list, page.first) + list->view->viewport_length;
    struct Focal_RowRange cut = {page.end, page.end};
    if (page.first < page.end)
        while (cut.end < list->props.count && Focal__LazyList_rowOffset(list, cut.end) < bottom) ++cut.end;
    return cut;
}

/* Fade the rows cut off under `page` in as it scrolls away, and out as it
 * arrives. */
static void fade_cut(struct Focal_LazyList *list, float start, struct Focal_RowRange page)
{
    const struct Focal_RowRange cut = cut_rows(list, page);
    const float top = start + Focal__LazyList_rowOffset(list, page.first);
    float strip = Focal__LazyList_rowOffset(list, page.first) + list->view->viewport_length -
        Focal__LazyList_rowOffset(list, page.end);
    if (strip < 1.0f) strip = 1.0f;
    for (uint32_t row = cut.first; row < cut.end; ++row)
        Focal_ScrollView_drive(list->view, Focal_LazyList_cellID(list->id, row),
                               FOCAL_ANIMATE_OPACITY, -top / strip, 1.0f / strip, 0.0f, 1.0f);
}

/* A paged list's page that holds row `index`: its rows first..end - 1. Pages
 * start at row 0 and hold the whole rows that fit the viewport, or start
 * where the caller's page_break says. Finding one
 * asks every page boundary before it whether its row takes focus, so the
 * page found is kept for each placement frame until the list is declared
 * again. */
static struct Focal_RowRange page(struct Focal_LazyList *list, uint32_t index)
{
    const struct Focal_LazyListProps *p = &list->props;
    const float viewport = list->view ? list->view->viewport_length : 0.0f;
    struct Focal_RowRange page = {0, p->count};
    uint32_t row = 0;
    if (!(viewport > 0.0f)) return page;
    if (viewport == list->page_viewport && index >= list->page_first && index < list->page_end)
        return (struct Focal_RowRange){list->page_first, list->page_end};
    if (p->page_break) {
        for (row = 1; row < p->count; ++row) {
            if (!p->page_break(p->context, row)) continue;
            if (index < row) {
                page.end = row;
                break;
            }
            page.first = row;
        }
        row = p->count;
    }
    while (row < p->count) {
        if (row > page.first && Focal__LazyList_rowOffset(list, row + 1u) - Focal__LazyList_rowOffset(list, page.first) > viewport) {
            uint32_t next = row, after = row, last;
            while (next > page.first + 1u && !Focal__LazyList_focusable(p, next - 1u)) --next;
            /* Rows past the boundary none of which takes focus (an INFO
             * group under its heading at the list's end) would have a page
             * no focus reaches: the last row that takes focus shows them
             * instead, on a last page that ends with them and starts where
             * they fit (at that row at the latest). The rows before it keep
             * their page, headings included. */
            for (after = next; after < p->count && !Focal__LazyList_focusable(p, after); ++after) {}
            if (after == p->count) {
                uint32_t tail = next;
                for (last = next; last > page.first && !Focal__LazyList_focusable(p, last - 1u); --last) {}
                while (tail > page.first + 1u &&
                       Focal__LazyList_rowOffset(list, p->count) - Focal__LazyList_rowOffset(list, tail - 1u) <= viewport) --tail;
                if (last && tail > last - 1u) tail = last - 1u > page.first ? last - 1u : page.first + 1u;
                /* The two pages overlap: neither is kept, as the kept page
                 * answers every row inside it. */
                if (index >= tail && index + 1u >= last) {
                    page.first = tail;
                    page.end = p->count;
                } else {
                    page.end = next;
                }
                return page;
            }
            if (index < next) {
                page.end = next;
                break;
            }
            page.first = row = next;
            continue;
        }
        ++row;
    }
    list->page_first = page.first;
    list->page_end = page.end;
    list->page_viewport = viewport;
    return page;
}

/* The room a paged list whose caller breaks its pages needs for its last
 * page, when it is declared before its view has a viewport (a new view: a
 * tab entered at a row of its last screen). Without it the list's first
 * length is its rows' alone, and the opening reveal of a row on a short
 * last page rests on the list's end (scrolls are kept within the length
 * the view took), however the list is declared later. Such pages do not
 * depend on the viewport and the first page stands for it (a body's
 * screens fill it), so the row is revealed at once. Asked only for a list
 * opened at a later row, and then only the breaks of its first and last
 * page. 0 without page_break: pages that follow the viewport wait for it.
 *
 * X-Processor 5 bodies ask it for every new list (a tab shown, opened at
 * its first row too): the first frame's scroll indicator is then sized for
 * the length through the last page, and when the first page fills the
 * viewport the placement takes it without another pass (lazy_list.c), so
 * no second frame follows to correct the indicator. The breaks are asked
 * once each, in row order, as page() asks them (a menu reads its rows
 * with a cursor that runs forward). */
static float broken_pages_length(struct Focal_LazyList *list)
{
    const struct Focal_LazyListProps *p = &list->props;
    uint32_t first_end = 1, last_first = p->count - 1u;
#ifndef __arm__
    list->paged_first = 0.0f;
#endif
    if (!p->page_break || !p->count) return 0.0f;
#ifndef __arm__
    first_end = p->count;
    last_first = 0;
    for (uint32_t row = 1; row < p->count; ++row) {
        if (!p->page_break(p->context, row)) continue;
        if (first_end == p->count) first_end = row;
        last_first = row;
    }
    list->paged_first = Focal__LazyList_rowOffset(list, first_end) - Focal__LazyList_rowOffset(list, 0);
#else
    while (first_end < p->count && !p->page_break(p->context, first_end)) ++first_end;
    while (last_first > 0 && !p->page_break(p->context, last_first)) --last_first;
#endif
    return Focal__LazyList_rowOffset(list, last_first) + Focal__LazyList_rowOffset(list, first_end) - Focal__LazyList_rowOffset(list, 0);
}

/* Through the last page, which fills the viewport too: it starts at its first
 * row. */
static float length(struct Focal_LazyList *list)
{
    const float viewport = list->view->viewport_length;
    if (viewport > 0.0f)
        return Focal__LazyList_rowOffset(list, page(list, list->props.count - 1u).first) + viewport;
#ifndef __arm__
    return broken_pages_length(list);
#else
    return list->reveal_initial ? broken_pages_length(list) : 0.0f;
#endif
}

/* A page shows its own rows only: the next row would be cut off. While it
 * glides in, the rows it passes show too. */
static void window(struct Focal_LazyList *list, struct Focal_RowRange *visible,
                   struct Focal_RowRange *resting)
{
    const struct Focal_RowRange shown = page(list, list->focused);
    if (shown.first != list->shown_first || shown.end != list->shown_end) {
        list->left_first = list->shown_first;
        list->left_end = list->shown_end;
        list->shown_first = shown.first;
        list->shown_end = shown.end;
        list->turned = 1;
    }
    *resting = shown;
    *visible = Focal_ScrollPhysics_moving(&list->view->physics) ?
        Focal_RowRange_wanted(*visible, shown, 0u, list->props.count) : shown;
}

/* What a page cuts off is not shown at rest. */
static void show(struct Focal_UI *ui, const struct Focal_LazyList *list, uint16_t cell,
                 uint32_t row)
{
    const struct Focal_RowRange cut = cut_rows(list,
        (struct Focal_RowRange){list->shown_first, list->shown_end});
    Focal_Layer_setOpacity(ui->tree, cell, Focal_RowRange_has(cut, row) ? 0.0f : 1.0f);
}

static void fade(struct Focal_UI *ui, struct Focal_LazyList *list, float start)
{
    const int moving = Focal_ScrollPhysics_moving(&list->view->physics);
    const int turned = list->turned && list->left_end;
    list->turned = 0;
    if (!turned && (!list->fading || moving)) return;
    for (uint32_t row = list->first_cell; row < list->first_cell + list->cell_count; ++row) {
        const uint16_t cell = Focal_Layer_find(ui->tree, Focal_LazyList_cellID(list->id, row));
        if (cell != FOCAL_LAYER_NONE) show(ui, list, cell, row);
    }
    if (moving) {
        fade_cut(list, start, (struct Focal_RowRange){list->left_first, list->left_end});
        fade_cut(list, start, (struct Focal_RowRange){list->shown_first, list->shown_end});
    }
    list->fading = (uint8_t)moving;
}

const struct Focal_ListPaging Focal_listPaging = {page, length, window, show, fade};
