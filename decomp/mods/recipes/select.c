/* SELECT AS CURRENT, and the SELECT that waits for the SD card.
 *
 * This file names no stock function or address, so tests/select_check.c runs
 * it on the host. */
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "recipes.h"

extern int recipes_leave_applying;

/* A catalog index or RECIPES_STOCK_TARGET; -1 when none. */
X70_SHARED static volatile int pending_select = -1, pending_posted;
X70_SHARED static RecipesSelectionDone pending_selection_done;
/* The file of a SELECT pressed during other SD card work; "" otherwise. The
 * catalog can be read again before it runs, which moves its index. */
X70_SHARED static char waiting_file[sizeof recipes_files[0].file];

/* A C slot whose file is being read for its selection, or 0. */
X70_SHARED static volatile int pending_slot;
/* That read was started for this selection, not by other work. */
X70_SHARED static int pending_read;

static int is_stock(int target) { return target <= RECIPES_STOCK_TARGET(1); }

static int select_now(int target)
{
    const struct recipe *r;
    if (is_stock(target)) return recipes_recall_stock(RECIPES_STOCK_TARGET(target));
    r = recipes_recipe(target);
    if (!r) return -4;
    recipes_apply(r, &recipes_status.report);
    recipes_accept_file(target, recipes_slot(target));
    return 0;
}

/* A Q/Fn preview has already changed the live settings; its entry snapshot
 * is the source that can have unsaved changes. */
static int switch_changes(void)
{
    if (recipes_preview_selection() >= 0) return recipes_preview_changes(0);
    return recipes_current() >= 0 ? recipes_differences(recipes_current(), 0) : 0;
}

/* What the read of the slot's file gave: its recipe, the camera's own slot, or
 * no answer, which changes nothing. */
static void finish_pending_slot(void)
{
    const int slot = pending_slot;
    const enum recipes_slot_state state = recipes_slot_state(slot);
    RecipesSelectionDone done = pending_selection_done;
    int rc;
    if (state == RECIPES_SLOT_WAITS && recipes_status.busy) return; /* more work began: the poll posts again */
    if ((state == RECIPES_SLOT_UNREAD || state == RECIPES_SLOT_UNREADABLE) && !pending_read &&
        recipes_request_slot(slot) >= 0) {
        pending_read = 1;
        return;
    }
    pending_slot = 0;
    pending_selection_done = 0;
    rc = state == RECIPES_SLOT_WAITS ? -1 : -4;
    if (state == RECIPES_SLOT_RECIPE) rc = recipes_select_notify(recipes_slot_file(slot), done);
    else if (state != RECIPES_SLOT_WAITS && state != RECIPES_SLOT_UNREAD)
        rc = recipes_select_notify(RECIPES_STOCK_TARGET(slot), done);
    if (rc >= 0) return;
    if (done) done(rc);
    recipes_notice(rc);
}

static void finish_pending_select(void)
{
    int index = pending_select;
    int rc = recipes_status.result;
    RecipesSelectionDone done = pending_selection_done;
    pending_posted = 0;
    if (pending_slot) { finish_pending_slot(); return; }
    if (waiting_file[0] && recipes_status.busy) return; /* more work began: the poll posts again */
    pending_select = -1;
    pending_selection_done = 0;
    if (waiting_file[0]) {
        /* The work that finished was not this selection's: start it now. */
        if (index < recipes_status.count && !strcmp(waiting_file, recipes_files[index].file))
            rc = recipes_select_notify(index, done);
        else
            rc = -4;
        waiting_file[0] = 0;
    } else if (rc >= 0 && (is_stock(index) ||
                          (index >= 0 && index < recipes_status.count && recipes_recipe(index))))
        /* Loaded now: run the switch, which reviews unsaved changes. */
        rc = recipes_select_notify(index, done);
    else if (rc >= 0)
        rc = -4;
    if (rc < 0 && done) done(rc);
}

/* A SELECT that had to load its file finishes from the mod's timer poll: the
 * apply belongs on the UI task, and the request may complete without the
 * pacer delivering FM_CardJobCompleted. Post once per request. */
void recipes_select_poll(void)
{
    if (!recipes_select_pending() || pending_posted || recipes_status.busy) return;
    if (x70_menu_post(finish_pending_select) == 0) pending_posted = 1;
}
int recipes_select_pending(void) { return pending_select != -1 || pending_slot; }
int recipes_select_slot_pending(void) { return pending_slot != 0; }
/* Tests call it by symbol: the queued UI action without a menu session. */
int recipes_select_finish(void) { finish_pending_select(); return 0; }
X70_TOOL_ENTRY(recipes_select_finish);

int recipes_select_slot(int slot, RecipesSelectionDone done)
{
    const int busy = recipes_status.busy;
    int rc;
    if (recipes_select_pending() || recipes_leave_reviewing() || recipes_leave_pending()) return -1;
    rc = recipes_request_slot(slot);
    /* Another file's read, or other work, ends first; then the slot's begins. */
    if (rc < 0 && !busy) return rc;
    pending_read = rc >= 0;
    pending_selection_done = done;
    pending_slot = slot;
    recipes_wake();
    return 0;
}

int recipes_select_notify(int index, RecipesSelectionDone done)
{
    const struct recipe *r;
    int rc;
    if (!is_stock(index) && (index < 0 || index >= recipes_status.count)) return -4;
    if (recipes_status.busy || recipes_select_pending() || recipes_leave_reviewing() ||
        recipes_leave_pending()) return -1;
    r = recipes_recipe(index);
    if (!is_stock(index) && !r && recipes_slot(index)) return recipes_select_slot(recipes_slot(index), done);
    if (index == recipes_current()) {
        recipes_status.result = 0;
        if (done) done(0);
        return 0;
    }
    if (!is_stock(index) && !r) {
        rc = recipes_request(index);
        if (rc < 0) return rc;
        pending_selection_done = done;
        pending_select = index;
        return 0;
    }
    /* A Q/Fn preview is its own transaction: its commit applies the shown
     * destination instead of reviewing the entry's unsaved changes. */
    if (!recipes_leave_applying && recipes_preview_selection() < 0 && switch_changes()) {
        if (recipes_auto_update) {
            rc = recipes_save_changes();
            if (rc < 0) return rc;
            pending_selection_done = done;
            pending_select = index;
            return 0;
        }
        /* Without a menu surface there is no review to answer; the live-view
         * callers (a disposable roll's pinned recipe, the power-on restore)
         * switch directly. */
        if (recipes_leave_file(index, done)) return 0;
    }
    rc = select_now(index);
    if (rc == 0 && done) done(0);
    return rc;
}

int recipes_select(int index)
{
    /* Opening a setting loads its file. A press during that load, or any
     * other SD card work, waits for it instead of being lost. */
    if (recipes_status.busy && index >= 0 && index < recipes_status.count &&
        !recipes_select_pending() && !recipes_leave_reviewing() && !recipes_leave_pending()) {
        strcpy(waiting_file, recipes_files[index].file);
        pending_select = index;
        return 0;
    }
    return recipes_select_notify(index, 0);
}
