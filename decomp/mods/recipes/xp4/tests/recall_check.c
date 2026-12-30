/* Host check of recall.c: queued recalls across a pending load, dropped completion posts,
 * cancellation of an outstanding load, and an empty-slot recall. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../recall.c"

static const RecipesXp4_Ref refs[2] = {
    {"A.JSN", FM_RECIPE_RECIPES},
    {"B.JSN", FM_RECIPE_RECIPES},
};
static const char *slot_files[RECIPES_XP4_SLOTS + 1] = {0, "A.JSN", "B.JSN", 0};

static int load_starts;
static int load_result;
static int catalog_state;
static RecipesXp4_LoadDone completion;
static int apply_calls, forget_calls, not_applied_calls, shown_calls;
static const RecipesXp4_Recipe *applied, *shown;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
static int restore_calls, forget_recipe_calls;
void RecipesXp4_restore(void) { ++restore_calls; }
void RecipesXp4_forget(void) { ++forget_recipe_calls; }
#endif

static int selected_slot;
bool FM_CustomExtras_finishRecall(int slot, void (*work)(void))
{
    if (slot != selected_slot) return false;
    work();
    return true;
}

static int post_fail;
static void (*posts[4096])(void);
static int post_head, post_tail;
static const FM_Work *scheduled_work;
static unsigned scheduled_delay;

int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{
    scheduled_work = work;
    scheduled_delay = ms;
    return 1;
}

int x70_menu_post(void (*callback)(void))
{
    if (post_fail || post_tail == 4096) return -16;
    posts[post_tail++] = callback;
    return 0;
}
void x70_menu_redraw(void) {}
void x70_menu_refresh_checkpoint(void) {}
const char *RecipesXp4_slotFile(int slot)
{
    return slot >= 1 && slot <= RECIPES_XP4_SLOTS ? slot_files[slot] : 0;
}
int RecipesXp4_catalogState(void) { return catalog_state; }
int RecipesXp4_catalogFind(const char *file)
{
    int i;
    if (catalog_state != 2) return -1;
    for (i = 0; i < 2; ++i)
        if (!strcmp(refs[i].file, file)) return i;
    return -1;
}
const RecipesXp4_Ref *RecipesXp4_catalogRef(int index)
{
    return index >= 0 && index < 2 ? &refs[index] : 0;
}
int RecipesXp4_catalogLoad(const RecipesXp4_Ref *ref, RecipesXp4_LoadDone done)
{
    (void)ref;
    ++load_starts;
    completion = done;
    return load_result;
}
int RecipesXp4_apply(const RecipesXp4_Recipe *recipe)
{
    ++apply_calls;
    applied = recipe;
    return 1;
}
void RecipesXp4_forgetLoaded(void) { ++forget_calls; }
void RecipesXp4_chooserNotApplied(void) { ++not_applied_calls; }
void RecipesXp4_showApplied(const RecipesXp4_Recipe *recipe)
{
    ++shown_calls;
    shown = recipe;
}

static void reset_state(void)
{
    pending = 0;
    load_dropped = 0;
    loaded = 0;
    pending_slot = 0;
    cancelled = 0;
    load_starts = 0;
    load_result = 0;
    catalog_state = 2;
    completion = 0;
    apply_calls = forget_calls = not_applied_calls = shown_calls = 0;
    applied = shown = 0;
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    restore_calls = forget_recipe_calls = 0;
#endif
    post_fail = 0;
    post_head = post_tail = 0;
    scheduled_work = 0;
    scheduled_delay = 0;
}

static int run_one_post(void)
{
    void (*callback)(void);
    if (post_head == post_tail) return 0;
    callback = posts[post_head++];
    callback();
    if (post_head == post_tail) post_head = post_tail = 0;
    return 1;
}

static void recall_c(int slot)
{
    struct FM_CustomSettingRecalled recalled = {slot};
    selected_slot = slot;
    recipes_xp4_recalled(&recalled);
}

static void finish_load(const RecipesXp4_Recipe *recipe)
{
    RecipesXp4_LoadDone done = completion;
    assert(done);
    completion = 0;
    done(recipe);
}

int main(void)
{
    RecipesXp4_Recipe recipe_a = {0}, recipe_b = {0};
    int guard;

    /* A queued recall survives a dropped apply_loaded post: completion retries
     * through the work queue and dispatches the latest slot. */
    reset_state();
    recall_c(0);
    assert(run_one_post() && load_starts == 1 && pending == 1);
    recall_c(1);
    assert(pending_slot == 2 && run_one_post());
    assert(post_head == post_tail); /* no busy polling */
    post_fail = 1;
    finish_load(&recipe_a);
    assert(load_dropped == 1 && pending == 1 && loaded == 0 && scheduled_work);
    post_fail = 0;
    scheduled_work->run();
    assert(post_head != post_tail);
    assert(run_one_post());
    assert(load_starts == 2 && pending == 1 && load_dropped == 0 && pending_slot == 0);
    finish_load(&recipe_b);
    assert(run_one_post());
    assert(applied == &recipe_b && shown == &recipe_b && pending == 0);

    /* A new recall cancels the pending load; the canceled recipe never applies
     * and the latest slot loads after it drains. */
    reset_state();
    assert(RecipesXp4_applyRef(&refs[0]) == 0 && load_starts == 1);
    recall_c(1);
    assert(run_one_post());
    finish_load(&recipe_a);
    guard = 0;
    while (run_one_post() && guard++ < 100) {}
    assert(apply_calls == 0);
#ifdef RECIPES_XP4_NATIVE_SETTINGS
    assert(not_applied_calls == 0 && forget_recipe_calls == 1);
#else
    assert(not_applied_calls == 1);
#endif
    assert(load_starts == 2 && pending == 1 && pending_slot == 0);
    finish_load(&recipe_b);
    assert(run_one_post());
    assert(applied == &recipe_b && shown == &recipe_b && pending == 0);

    /* BASE was selected while the SD read was pending, without another slot recall. */
    reset_state();
    recall_c(0);
    assert(run_one_post() && load_starts == 1);
    selected_slot = 7;
    finish_load(&recipe_a);
    assert(run_one_post());
    assert(!apply_calls && !shown && !pending);

    /* A scan in progress is busy, not an empty slot: retry after it becomes ready. */
    reset_state();
    catalog_state = 1;
    recall_c(0);
    assert(run_one_post());
    assert(pending_slot == 1 && scheduled_work && load_starts == 0);
    assert(forget_calls == 0 && not_applied_calls == 0);
    catalog_state = 2;
    scheduled_work->run();
    assert(run_one_post() && load_starts == 1 && pending == 1);
    finish_load(&recipe_a);
    assert(run_one_post());
    assert(applied == &recipe_a && shown == &recipe_a && pending == 0);

    /* A persistent busy catalog exhausts the retry budget instead of applying later. */
    reset_state();
    catalog_state = 1;
    recall_c(0);
    retry_budget = 1;
    assert(run_one_post());
    assert(pending_slot == 1 && scheduled_work);
    scheduled_work->run();
    assert(run_one_post());
    assert(pending_slot == 0 && load_starts == 0 && forget_calls == 1 && not_applied_calls == 1);

    /* A slot that names no recipe forgets the loaded recipe and republishes
     * the chooser caption instead of leaving the old name. */
    reset_state();
    recall_c(2);
    assert(run_one_post());
    assert(load_starts == 0 && forget_calls == 1 && not_applied_calls == 1);

    /* Stock has recalled the slot before its file is read: a file that cannot be used leaves the
     * camera's own slot, and no recipe is in use any more. The next slot loads. */
    reset_state();
    recall_c(0);
    assert(run_one_post() && load_starts == 1);
    finish_load(0);
    assert(run_one_post());
    assert(!apply_calls && forget_calls == 1 && not_applied_calls == 1 && !pending);
    recall_c(1);
    assert(run_one_post() && load_starts == 2);
    finish_load(&recipe_b);
    assert(run_one_post());
    assert(applied == &recipe_b && shown == &recipe_b && forget_calls == 1);

    /* The same file in the chooser changed nothing: the recipe in use stays. */
    reset_state();
    assert(RecipesXp4_applyRef(&refs[0]) == 0);
    finish_load(0);
    assert(run_one_post());
    assert(!apply_calls && !forget_calls && not_applied_calls == 1 && !pending);

    /* A fresh manual apply supersedes a queued recall left by a dropped completion. */
    reset_state();
    assert(RecipesXp4_applyRef(&refs[0]) == 0 && load_starts == 1);
    recall_c(1);
    assert(run_one_post());
    post_fail = 1;
    finish_load(&recipe_a);
    assert(load_dropped == 1 && pending_slot == 2 && scheduled_work);
    post_fail = 0;
    assert(RecipesXp4_applyRef(&refs[1]) == 0);
    assert(load_starts == 2 && pending == 1 && pending_slot == 0);
    scheduled_work->run();
    while (run_one_post()) {
        assert(load_starts == 2);
    }
    finish_load(&recipe_b);
    assert(run_one_post());
    assert(applied == &recipe_b && shown == &recipe_b);

    /* A busy catalog preserves the latest recall and retries it from work. */
    reset_state();
    load_result = -16;
    recall_c(0);
    assert(run_one_post());
    assert(pending_slot == 1 && scheduled_work);
    load_result = 0;
    scheduled_work->run();
    assert(run_one_post());
    assert(load_starts == 2 && pending == 1);
    finish_load(&recipe_a);
    assert(run_one_post());
    assert(applied == &recipe_a && shown == &recipe_a && pending == 0);

#ifdef RECIPES_XP4_NATIVE_SETTINGS
    /* OFF cancels an outstanding native load and restores the snapshot. */
    reset_state();
    assert(RecipesXp4_applyRef(&refs[0]) == 0 && load_starts == 1);
    RecipesXp4_off();
    assert(restore_calls == 1 && pending_slot == 0);
    finish_load(&recipe_a);
    while (run_one_post()) {}
    assert(apply_calls == 0 && restore_calls == 1 && pending == 0 && pending_slot == 0);
#endif

    puts("recall ok");
    return 0;
}
