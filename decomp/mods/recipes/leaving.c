/* Hold a CURRENT switch while its unsaved changes are reviewed and, if
 * requested, saved. The destination is applied only after the card write
 * completes. Q/Fn previews keep their own snapshot; this review uses the
 * preview's entry settings, never the previewed destination. */
#include "x70mod.h"
#include "fm_event.h"
#include <string.h>
#include "api.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_dialog.h"
#include "recipes.h"

extern int recipes_menu_result;

enum { IDLE, REVIEW, SAVING, POSTED };
X70_SHARED int recipes_leave_state, recipes_leave_result;
X70_SHARED int recipes_leave_applying;
X70_SHARED static struct recipe leaving;
X70_SHARED static struct recipes_page_row old_rows[RECIPES_VALUE_ROWS], new_rows[RECIPES_VALUE_ROWS];
X70_SHARED static struct x70_dialog_review_row rows[RECIPES_VALUE_ROWS + FM_CUSTOM_VALUES];
X70_SHARED static int target_index;
X70_SHARED static char target_file[13], title[RECIPES_NAME_MAX + 18];
X70_SHARED static RecipesSelectionDone target_done;

static RecipesSelectionDone finish_review(void)
{
    RecipesSelectionDone done = target_done;
    target_done = 0;
    recipes_leave_state = IDLE;
    return done;
}

static void reject_target(int result)
{
    RecipesSelectionDone done = finish_review();
    if (done) done(result);
}

static int target_valid(void)
{
    if (target_index <= RECIPES_STOCK_TARGET(1)) return 1;
    return target_index >= 0 && target_index < recipes_status.count &&
        FM_RecipeName_equal(target_file, recipes_files[target_index].file);
}

static void apply_target(void)
{
    int rc;
    RecipesSelectionDone done = finish_review();
    recipes_leave_applying = 1;
    rc = recipes_select_notify(target_index, done);
    recipes_leave_applying = 0;
    recipes_menu_result = rc;
    if (rc < 0) {
        if (done) done(rc);
        x70_dialog_message(rc == -3 ? "NO CARD" : "FILE ERROR");
        return;
    }
    recipes_qfn_accept();
    if (!x70_menu_page_presenting()) x70_menu_close();
}

static void continue_load(void)
{
    if (recipes_leave_state != POSTED) return;
    if (!target_valid()) {
        reject_target(-4);
        recipes_menu_result = -4;
        x70_dialog_message("FILE ERROR");
        return;
    }
    apply_target();
}

static void reviewed(int choice)
{
    int rc;
    recipes_leave_result = choice;
    if (choice == 2) {
        reject_target(-1);
        return;
    }
    if (!target_valid()) {
        reject_target(-4);
        recipes_menu_result = -4;
        x70_dialog_message("FILE ERROR");
        return;
    }
    if (choice == 1) {
        apply_target();
        return;
    }
    rc = recipes_save_changes();
    recipes_menu_result = rc;
    if (rc < 0) {
        reject_target(rc);
        x70_dialog_message(rc == -13 ? "PROTECTED" : rc == -3 ? "NO CARD" : "FILE ERROR");
        return;
    }
    recipes_leave_state = SAVING;
}

/* 1 when the review is up, 0 when there was nothing to ask (including no
 * menu surface to ask on) and the switch can go ahead. */
int recipes_leave_file(int index, RecipesSelectionDone done)
{
    static const char *const buttons[] = {"Save", "Discard"};
    const struct recipe *saved;
    struct recipe_fields changed, row;
    int current = recipes_current(), i, count = 0;
    if (recipes_leave_state != IDLE) return 0;
    /* The camera's own C slot is left for like a file. */
    if (index == -1 || index >= recipes_status.count || index == current) return 0;
    saved = recipes_recipe(current);
    if (!saved) return 0;
    if (!(recipes_preview_selection() >= 0 ? recipes_preview_changes(&changed)
                                            : recipes_differences(current, &changed))) return 0;
    if (recipes_preview_selection() >= 0) {
        const struct recipe *entry = recipes_preview_entry();
        if (entry) leaving = *entry;
        else if (recipes_capture(&leaving, saved->name, 0) < 0) return 0;
    } else if (recipes_capture(&leaving, saved->name, 0) < 0) {
        return 0;
    }
    recipes_recipe_rows(saved, old_rows, RECIPES_VALUE_ROWS);
    recipes_recipe_rows(&leaving, new_rows, RECIPES_VALUE_ROWS);
    for (i = 0; i < RECIPES_VALUE_ROWS; ++i) {
        recipes_row_fields(i, &row);
        if (!FM_BITS_INTERSECT(changed, row)) continue;
        rows[count++] = (struct x70_dialog_review_row){
            .icon = old_rows[i].label_resource,
            .label = old_rows[i].label,
            .short_label = recipes_fields[i].key == RECIPE_WB ? "WB" : 0,
            .before = {old_rows[i].value_resource, old_rows[i].value},
            .after = {new_rows[i].value_resource, new_rows[i].value}
        };
    }
    count += recipes_custom_rows(saved, &leaving, &changed, rows + count);
    target_index = index;
    strcpy(target_file, index >= 0 ? recipes_files[index].file : "");
    strcpy(title, "Save Changes To ");
    strcpy(title + 16, saved->name);
    strcat(title, "?");
    recipes_leave_result = -1;
    target_done = done;
    recipes_leave_state = REVIEW;
    if (!x70_dialog_review(title, rows, count, buttons, 0, reviewed)) {
        /* Live view has no menu to carry the question. The caller switches
         * without one, as the power-on restore does. */
        (void)finish_review();
        recipes_menu_result = -1;
        return 0;
    }
    return 1;
}

int recipes_leave_pending(void) { return recipes_leave_state == SAVING || recipes_leave_state == POSTED; }
int recipes_leave_reviewing(void) { return recipes_leave_state == REVIEW; }

void recipes_leave_poll(void)
{
    recipes_select_poll();
    if (recipes_leave_state != SAVING || recipes_status.busy) return;
    if (recipes_status.result < 0) {
        reject_target(recipes_status.result);
        recipes_menu_result = recipes_status.result;
        x70_dialog_message(recipes_status.result == -13 ? "PROTECTED" :
                           recipes_status.result == -3 ? "NO CARD" : "FILE ERROR");
        return;
    }
    recipes_leave_state = POSTED;
    if (x70_menu_post(continue_load)) recipes_leave_state = SAVING;
}

static int input(unsigned int key, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (phase == FM_INPUT_KEY_RELEASE) return 0;
    if (recipes_leave_state == REVIEW) {
        if (key == 49) {
            if (!phase) x70_dialog_cancel();
            return 1;
        }
        if (key <= 9 && !FM_MenuDialog_presenterOwnsInput()) {
            x70_dialog_input(key, phase);
            return 1;
        }
    }
    if (recipes_leave_state == SAVING || recipes_leave_state == POSTED)
        return key <= 9 || key == 49;
    return 0;
}

static void init(void) { FM_Input_keyFilterRegister(input); }
FM_ON(FM_BootScreenOn, init);
