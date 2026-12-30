/* Applying a catalog recipe on the X-T3 (recipes_xp4.h): the load completes on the stock timer
 * task and posts the apply back to the UI task.
 *
 * C1-C7 recall subscribes to FM_CustomSettingRecalled (lib/custom-setting-extras), emitted after
 * stock custom_setting_recall and after the mods' per-slot extras are applied; the recipe applies
 * last, so a recipe's values win over an extra's. The handler must not read the SD card or touch the
 * catalog directly, it stages the slot and posts. Menu
 * and Q recalls go through setp_apply_row (property 0x2d), which calls custom_setting_recall
 * synchronously on the UI task inside the event dispatch loop after ui_next_event returns; saving
 * the recalled slot and posting via x70_menu_post therefore schedules recall_posted on a
 * subsequent ui_next_event pass, strictly after stock custom_setting_recall finishes copying the
 * slot into current settings. Never writes. */
#include "recipes_xp4.h"
#include "x70_menu.h"
#include "fm_custom_extra.h"
#include "fm_work.h"
#ifdef XPP_MENU_RESET
#include "fm_menu_stock_events.h"
#endif

/* Only touched on the UI task (RecipesXp4_applyRef and apply_loaded), except load_dropped which is
 * armed by the timer task only if x70_menu_post fails so pending cannot get stuck at 1. */
static int pending;                     /* a load or its apply is running */
static volatile int load_dropped;       /* timer task failed to post apply_loaded */
static const RecipesXp4_Recipe *volatile loaded;
static volatile int pending_slot;       /* 1..RECIPES_XP4_SLOTS staged by the entry hook */
static int loading_slot;                /* 1..RECIPES_XP4_SLOTS while the load is a recall's, 0 for the chooser's */
/* Keep an outstanding read serialized until its completion drains, but discard its apply:
 * a newer recall or OFF owns the settings now. */
static int cancelled;
#define RECALL_RETRY_MAX 500    /* 10s at 20ms: enough for a catalog scan, not an indefinite stale apply */
static volatile int retry_budget;

#ifdef RECIPES_XP4_NATIVE_SETTINGS
void RecipesXp4_off(void)
{
    cancelled = pending;
    pending_slot = 0;
    RecipesXp4_restore();
    RecipesXp4_showApplied(0);
}
#endif

static void recall_posted(void);
static void recall_retry(void);
FM_WORK_DEFINE(recall_retry_work, recall_retry, FM_PHASE_OVERLAYS);

static void recall_abandon(void)
{
    pending_slot = 0;
    if (pending && load_dropped) {
        pending = 0;
        load_dropped = 0;
    }
    RecipesXp4_forgetLoaded();
    RecipesXp4_chooserNotApplied();
}

/* The timer can reschedule work, but only the UI task may update the chooser. */
static int schedule_retry(void)
{
    if (retry_budget <= 0 || FM_Work_scheduleAfter(&recall_retry_work, 20) < 0) {
        pending_slot = 0;
        return 0;
    }
    --retry_budget;
    return 1;
}

static void apply_recipe(void)
{
    if (RecipesXp4_apply(loaded) <= 0) {
        RecipesXp4_chooserNotApplied();
        return;
    }
    RecipesXp4_showApplied(loaded);
    x70_menu_redraw();
    /* Stock's checkpoint ran when the chooser committed, before this async apply. */
    x70_menu_refresh_checkpoint();
}

/* UI task. A recall's recipe is part of that recall; it is dropped when another setting was selected
 * while it loaded, and that setting's own recipe loads next. */
static void apply_loaded(void)
{
    if (loaded && !cancelled) {
        if (loading_slot)
            (void)FM_CustomExtras_finishRecall(loading_slot - 1, apply_recipe);
        else
            apply_recipe();
    } else {
        /* A recalled slot keeps its own settings, so no recipe is in use any more. The chooser changed
         * nothing: the recipe in use stays. */
        if (loading_slot)
            RecipesXp4_forgetLoaded();
#ifdef RECIPES_XP4_NATIVE_SETTINGS
        if (!cancelled)
#endif
            RecipesXp4_chooserNotApplied();
    }
    loaded = 0;
    cancelled = 0;
    pending = 0;
    recall_posted();
}

/* Timer task: the load finished. Always defer clearing pending to the UI task via apply_loaded. */
static void load_done(const RecipesXp4_Recipe *recipe)
{
    loaded = recipe;
    if (x70_menu_post(apply_loaded) < 0) {
        loaded = 0;
        load_dropped = 1;
        if (pending_slot && x70_menu_post(recall_posted) < 0)
            (void)schedule_retry();
    }
}

/* UI task: runs after custom_setting_recall and its caller return. A slot recalled during a load
 * stays staged for apply_loaded. A slot that names no recipe (or one no longer on the SD card)
 * leaves the slot's own settings, so no recipe is in use any more. */
static void recall_posted(void)
{
    int slot = pending_slot;
    int status;
    if (slot <= 0 || (pending && !load_dropped))
        return;
    status = RecipesXp4_recallSlot(slot);
    if (status == -16) {
        pending_slot = slot;
        if (schedule_retry()) return;
    }
    if (status)
        recall_abandon();
    else
        pending_slot = 0;
}

/* Timer task: bounded retry when either posting recall_posted or loading a slot was refused. */
static void recall_retry(void)
{
    if (pending_slot && x70_menu_post(recall_posted) < 0)
        (void)schedule_retry();
}

int RecipesXp4_applyRef(const RecipesXp4_Ref *ref)
{
    int status;
    if (pending) {
        if (!load_dropped)
            return -16;
        pending = 0;
        load_dropped = 0;
    }
    pending_slot = 0;   /* a fresh apply supersedes any recall still queued behind the old load */
    cancelled = 0;
    pending = 1;
    loading_slot = 0;
    status = RecipesXp4_catalogLoad(ref, load_done);
    if (status)
        pending = 0;
    return status;
}

int RecipesXp4_recallSlot(int slot)
{
    const char *file;
    int index, status;
    if (slot < 1 || slot > RECIPES_XP4_SLOTS)
        return -2;
    file = RecipesXp4_slotFile(slot);
    if (!file)
        return -2;
    index = RecipesXp4_catalogFind(file);
    if (index < 0) {
        int state = RecipesXp4_catalogState();
        return state == 0 || state == 1 ? -16 : -2;     /* scanning is busy, not an empty slot */
    }
    status = RecipesXp4_applyRef(RecipesXp4_catalogRef(index));
    if (!status)
        loading_slot = slot;    /* before apply_loaded: both run on the UI task */
    return status;
}

/* FM_CustomSettingRecalled: slot 0..6 are C1..C7 recalls; 7 skips the copy. lib/custom-setting-extras
 * owns the hook on custom_setting_recall and emits this after stock and its own values are in, on
 * the UI task. */
static void recipes_xp4_recalled(const struct FM_CustomSettingRecalled *recalled)
{
    cancelled = pending;
    pending_slot = 0;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    RecipesXp4_forget();
    RecipesXp4_showApplied(0);
#endif
    if (recalled->slot >= 0 && recalled->slot < RECIPES_XP4_SLOTS) {
        retry_budget = RECALL_RETRY_MAX;
        pending_slot = recalled->slot + 1;
        if (x70_menu_post(recall_posted) < 0 && !schedule_retry())
            recall_abandon();
    }
}
FM_ON(FM_CustomSettingRecalled, recipes_xp4_recalled);

#ifdef XPP_MENU_RESET
/* STILL MENU RESET has put back what the last recipe set, so no recipe is in use: the RECIPES row reads --- as after a
 * start. The recipe files and the recipes of C1-C7 stay. */
static void recipe_menu_reset(const struct FM_StockMenuReset *reset)
{
    if (reset->menu != FM_STOCK_MENU_STILL) return;
    RecipesXp4_forgetLoaded();
    RecipesXp4_chooserNotApplied();
}
FM_ON(FM_StockMenuReset, recipe_menu_reset);
#endif
