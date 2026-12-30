/* Q's assignment page, pushed inside the Q app (q_assignment.h). The page's
 * drawing is shared (q_assignment_view.c); this is the X70's session around
 * it: the qfn assignment transaction, the slot and choice data from the menu
 * model, and the keys. */
#include "q_assignment.h"
#include "q_assignment_view.h"
#include "q_menu.h"
#include "assets.h"
#include "focal_components.h"
#include "menu_rows.h"
#include "session_internal.h"
#include "stock_screen.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include "x70_qfn.h"
#include "focal_focus.h"
#include <string.h>

extern void ui_rebuild_custom_setting_menu(void);

#define Q_PAGE CLAY_ID("focalized-ui-q-assignment")

/* The page as this body fills it, every pass. */
static struct Focalized_QAssignmentView view;

int Focalized_QAssignment_push(struct Focalized_QAssignment *page, unsigned int tile)
{
    if (page->page != FOCALIZED_Q_PAGE_ROOT || Focalized_stockQEditorLocked() ||
        x70_qfn_q_edit_begin()) return 0;
    page->page = FOCALIZED_Q_PAGE_ASSIGNMENT;
    page->opening = tile;
    page->choice_count = 0;
    return 1;
}

void Focalized_QAssignment_pop(struct Focalized_QAssignment *page)
{
    if (page->page == FOCALIZED_Q_PAGE_ROOT) return;
    page->page = FOCALIZED_Q_PAGE_ROOT;
    page->choice_count = 0;
    x70_qfn_q_edit_end();
}

static const struct Focal_Grid *page_grid(const struct Focalized_QAssignment *page)
{
    return page->slot.grid;
}

/* The function each slot holds: its badge, as the page's grid draws it. */
static void fill_slots(struct Focalized_QAssignment *page)
{
    unsigned int tile;
    for (tile = 0; tile < 16; ++tile) {
        struct Focalized_MenuItem slot;
        struct Focal_ResolvedAsset asset = {0};
        if (!Focalized_qSlot(tile, &slot)) continue;
        slot.grid->read(&slot, &page->scratch);
        (void)Focalized_x70AssetResolve(page->scratch.icon_role, &asset);
        view.slots[tile].artwork = asset.id ? asset.id : page->scratch.icon_vector ?
            page->scratch.icon_vector : page->scratch.icon_glyph;
        view.slots[tile].enabled = 1;
    }
}

static void slot_focused(void *context, unsigned int index)
{
    struct Focalized_QAssignment *page = context;
    page->opening = index;
    Focalized_sessionRedraw();
}

/* The functions the open tile can hold. */
static int page_choices(const struct Focalized_QAssignment *page, struct qfn_stock_action *out)
{
    return Focalized_qSlotChoices(page->tile, out);
}

/* The place of the function the open tile holds, or -1. */
static int page_current(const struct Focalized_QAssignment *page)
{
    struct qfn_stock_action choices;
    return page_choices(page, &choices) ?
        qfn_stock_index(&choices, qfn_stock_selected(&choices)) : -1;
}

/* The key of the open tile's choice `index`. */
static unsigned int page_key(const struct Focalized_QAssignment *page, unsigned int index)
{
    struct qfn_stock_action choices;
    return page_choices(page, &choices) ? qfn_stock_key(&choices, index) : ACTION_VALUE_NONE;
}

static void open_choices(void *context, unsigned int index)
{
    struct Focalized_QAssignment *page = context;
    struct qfn_stock_action choices;
    int current;
    if (!Focalized_qSlot(index, &page->slot) || !Focalized_qSlotChoices(index, &choices)) return;
    page->choice_count = qfn_stock_count(&choices);
    if (!page->choice_count) return;
    page->tile = index;
    current = page_current(page);
    page->choice_opening = current >= 0 && (unsigned int)current < page->choice_count ?
        (unsigned int)current : 0u;
    page->page = FOCALIZED_Q_PAGE_CHOICES;
    Focal_waitForLayout();
    Focalized_sessionRedraw();
}

static void close_choices(struct Focalized_QAssignment *page)
{
    if (page->page != FOCALIZED_Q_PAGE_CHOICES) return;
    page->page = FOCALIZED_Q_PAGE_ASSIGNMENT;
    Focalized_sessionRedraw();
}

/* ---- The choices ----------------------------------------------------- */

static int choice_status(const struct Focalized_QAssignment *page, unsigned int key)
{
    const struct Focalized_MenuSource *source = page->model->source;
    int status = source->option_status ?
        source->option_status(source->context, &page->slot, key) : -1;
    struct qfn_stock_action choices;
    if (status >= 0) return status;
    return page_choices(page, &choices) && qfn_stock_allowed(&choices, key);
}

static int choice(const void *context, unsigned int index, struct Focal_Row *row)
{
    const struct Focalized_QAssignment *page = context;
    const struct Focal_Grid *grid = page_grid(page);
    if (index >= page->choice_count) return 0;
    unsigned int key = page_key(page, index);
    memset(row, 0, sizeof *row);
    grid->option(&page->slot, key, row);
    /* A choice another tile holds shows that tile's coordinate. */
    int holder = grid->holder(&page->slot, key);
    if (holder >= 0) Focal_Grid_coordinate(row->value.utf8, grid, (unsigned int)holder);
    row->disabled = (unsigned char)!choice_status(page, key);
    return 1;
}

static int choice_allowed(const void *context, uint32_t index)
{
    const struct Focalized_QAssignment *page = context;
    return index < page->choice_count &&
        choice_status(page, page_key(page, index));
}

static int choice_current_live(const void *context)
{
    const struct Focalized_QAssignment *page = context;
    return page_current(page);
}

/* The function joins Q's assignment transaction (qfn_stock_apply). */
static void choice_selected(struct Focalized_QAssignment *page, unsigned int index)
{
    struct qfn_stock_action choices;
    if (!choice_allowed(page, index) || !page_choices(page, &choices)) return;
    qfn_stock_commit(&choices, qfn_stock_key(&choices, index));
    /* The Q presentation under this page reads stock's native tree. Stock
     * rebuilds it when the assignment returns to Q; this page must too. */
    ui_rebuild_custom_setting_menu();
    close_choices(page);
}

static void choice_rows(void *context, const struct Focal_LazyRows *rows)
{
    (void)context;
    if (rows->resting_changed) Focalized_sessionRedraw();
}

static void choice_focused(void *context, unsigned int index)
{
    struct Focalized_QAssignment *page = context;
    page->choice_opening = index;
    Focalized_sessionRedraw();
}

static void choice_chosen(void *context, unsigned int index)
{
    choice_selected(context, index);
}

static void choice_dismissed(void *context)
{
    close_choices(context);
}

static void choices_moved_out(void *context)
{
    struct Focalized_QAssignment *page = context;
    if (page->page != FOCALIZED_Q_PAGE_CHOICES) page->choice_count = 0;
    Focalized_sessionRedraw();
}

static void page_back(void *context);

static const struct Focalized_QAssignmentViewDelegate page_delegate = {
    .slot_focused = slot_focused,
    .slot_selected = open_choices,
    .back = page_back,
    .choice_focused = choice_focused,
    .choice_chosen = choice_chosen,
    .choice_dismissed = choice_dismissed,
    .choice_rows = choice_rows,
    .choice_moved_out = choices_moved_out,
};

/* ---- The page -------------------------------------------------------- */

static void page_back(void *context)
{
    Focalized_QAssignment_pop(context);
    Focalized_sessionRedraw();
}

/* The open tile's choices, and the sheet that shows them. */
static void fill_choices(struct Focalized_QAssignment *page)
{
    const struct Focal_Grid *grid = page_grid(page);
    int current = page_current(page);
    memset(&page->option_title, 0, sizeof page->option_title);
    if (grid) {
        grid->read(&page->slot, &page->option_title);
        page->option_title.icon_glyph = grid->title_glyph;
    }
    view.choices.title = page->option_title;
    view.choices.tile = page->tile;
    view.choices.count = page->choice_count;
    view.choices.hint_count = page->slot.footer_hint_count;
    if (page->slot.footer_hints)
        memcpy(view.choices.hints, page->slot.footer_hints,
               sizeof view.choices.hints[0] * 2);
    view.choices.current = current;
    view.choices.focused = page->choice_opening;
    view.choices.serial = 1;
    view.choices.presented = page->page == FOCALIZED_Q_PAGE_CHOICES;
}

void Focalized_QAssignment(struct Focalized_QAssignmentProps props)
{
    struct Focalized_QAssignment *page = props.page;
    struct Focalized_MenuItem focused;
    unsigned int tile = page->opening;
    if (!Focalized_qSlot(tile, &focused) && !Focalized_qSlot(0, &focused)) return;
    focused.grid->read(&focused, &page->title);
    page->title.icon_glyph = focused.grid->title_glyph;

    memset(&view, 0, sizeof view);
    view.page = Q_PAGE;
    view.grid = focused.grid;
    view.title = page->title;
    view.focused = page->opening;
    view.context = page;
    view.delegate = &page_delegate;
    view.owns_input = 1;
    view.paints_background = 1;
    fill_slots(page);
    if (page->choice_count) {
        fill_choices(page);
        view.choices.rows.row = choice;
        view.choices.rows.allowed = choice_allowed;
        view.choices.rows.current = choice_current_live;
        view.choices.rows_context = page;
    }
    Focalized_QAssignmentViewDeclare(&view);
}

int Focalized_QAssignment_respond(struct Focalized_QAssignment *page, const struct Focal_Event *event)
{
    if (page->page == FOCALIZED_Q_PAGE_ROOT) return 0;
    if (event->kind == FOCAL_BACK) {
        if (page->page == FOCALIZED_Q_PAGE_CHOICES) close_choices(page);
        else page_back(page);
        Focalized_sessionRedraw();
    }
    return 1;
}
