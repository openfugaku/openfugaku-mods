/* AUTO-UPDATE CURRENT saves the user's edits of CURRENT. Applying,
 * previewing or restoring a recipe commits values through stock too, and
 * those must not count: ../preview.c runs here with ../live_current.c, and
 * each such commit asks recipes_live_is_current(). */
#include <stdio.h>
#include <string.h>
#include "../recipes.h"
#include "ui/record/ui_input_settings.h"

enum { A, B };                              /* C1 (CURRENT) and C2; C3 is the camera's own */
#define STOCK 2
#define NONE 7

struct shared_ui_input_settings ui_input_settings;
unsigned char ui_input_base_snapshot[sizeof ui_input_settings], preview_selected_custom;
int recipes_menu_load_requests, recipes_leave_state;
struct recipes_status recipes_status;
char recipes_loaded_file[13];

static struct recipe files[2];
static int current = A, applying, commits, counted, failures;

static void expect(int ok, const char *what)
{ if (!ok) { printf("FAIL %s\n", what); ++failures; } }
/* Stock's commit, which emits FM_SettingApplied. */
static void commit(void) { ++commits; counted += recipes_live_is_current(); }
static void none_counted(const char *what)
{ expect(commits > 0 && !counted, what); commits = counted = 0; }

int recipes_applying(void) { return applying; }
int recipes_current(void) { return current; }
int recipes_slot_file(int slot) { return slot == 1 ? A : slot == 2 ? B : -1; }
enum recipes_slot_state recipes_slot_state(int slot)
{ return slot <= 2 ? RECIPES_SLOT_RECIPE : RECIPES_SLOT_UNREADABLE; }
const struct recipe *recipes_recipe(int index) { return index == A || index == B ? &files[index] : 0; }
int recipes_request(int index) { (void)index; return 0; }
int recipes_differences(int index, struct recipe_fields *fields) { (void)index; FM_BITS_ZERO(*fields); return 0; }
int recipes_capture(struct recipe *r, const char *name, struct recipes_report *report)
{ (void)report; memset(r, 0, sizeof *r); strcpy(r->name, name); return 0; }
/* The profile's white balance: a recipe's or a C slot's is 1, the user's 0.
 * Stock's snapshot does not hold it; only a commit puts it back. */
static unsigned int white_balance;
unsigned int recipes_white_balance(void) { return white_balance; }
void recipes_commit_white_balance(unsigned int key) { white_balance = key; commit(); }
static int apply(void) { applying = 1; white_balance = 1; commit(); applying = 0; return 0; }
int recipes_apply_preview(const struct recipe *r) { (void)r; return apply(); }
int recipes_apply(const struct recipe *r, struct recipes_report *report) { (void)r; (void)report; return apply(); }
int recipes_apply_stock(int slot, int persist) { (void)slot; (void)persist; return apply(); }
void recipes_persist_live_choices(void) { apply(); }
void recipes_accept_stock(int slot, int result) { (void)slot; (void)result; current = -1; }
void recipes_notice(int result) { (void)result; }
int recipes_request_slot(int slot) { (void)slot; return 0; }
int recipes_reading(void) { return 0; }
int recipes_slots_retry(void) { return 0; }
int recipes_select_slot(int slot, RecipesSelectionDone done) { (void)slot; (void)done; return -4; }
int recipes_select_notify(int index, RecipesSelectionDone done)
{ apply(); current = index; if (done) done(0); return 0; }
void recipes_unselect(void) { current = -1; }
void recipes_recall_publish(unsigned int selected) { (void)selected; }
void recipes_cache_current(int index) { (void)index; }

void x70_stock_choice_capture(x70_stock_choice_snapshot *s, int custom) { (void)s; (void)custom; }
int x70_stock_choice_restore(const x70_stock_choice_snapshot *s, int custom, int persist)
{ (void)s; (void)custom; (void)persist; commit(); return 0; }
void FM_CustomSettings_snapshot(struct FM_CustomSnapshot *s, enum FM_CustomScope scope) { (void)s; (void)scope; }
void FM_CustomSettings_apply(const struct FM_CustomValues *v, int persist, enum FM_CustomScope scope)
{ (void)v; (void)persist; (void)scope; }
void FM_CustomSettings_restore(const struct FM_CustomSnapshot *s) { (void)s; }

void ui_update_setting_value_snapshot(unsigned int page, unsigned int setting) { (void)page; (void)setting; }
void ui_backup_snapshot_active_body_forward(void) {}
void ui_copy_input_snapshot(void *to, const void *from) { (void)to; (void)from; }
void ui_input_swap_state(int state) { (void)state; }
void ui_restore_backup_body_and_input_snapshot(void) {}
int ui_apply_record_params_after_avout(void) { return 0; }
int x70_menu_post(void (*work)(void)) { work(); return 0; }

int main(void)
{
    strcpy(files[A].name, "A"); strcpy(files[B].name, "B");
    expect(recipes_live_is_current(), "the user's edits count");

    recipes_qfn_preview(B);
    none_counted("previewing B");
    expect(!recipes_live_is_current(), "an edit while B is shown is not A's");
    recipes_qfn_cancel();
    none_counted("canceling restores A");
    expect(!white_balance, "canceling puts the white balance back");
    expect(recipes_live_is_current(), "edits count again after cancel");

    recipes_qfn_preview(A);
    none_counted("previewing A");
    expect(recipes_live_is_current(), "an edit while A is shown is A's");
    recipes_qfn_preview(NONE);
    none_counted("previewing NONE");
    expect(!recipes_live_is_current(), "an edit while NONE is shown is not A's");
    recipes_qfn_cancel();
    none_counted("canceling NONE");

    recipes_qfn_preview(STOCK);
    recipes_preview_poll();                 /* its file was read */
    none_counted("previewing the camera's own C3");
    expect(!recipes_live_is_current(), "an edit while it is shown is not A's");
    recipes_qfn_cancel();
    none_counted("canceling it");
    expect(!white_balance, "canceling the camera's own C3 puts the white balance back");

    expect(recipes_scope_begin(&files[B]) == 0, "a scope begins");
    expect(!recipes_live_is_current(), "a scope's settings are not A's");
    recipes_scope_end();
    none_counted("a scope");
    expect(!white_balance, "a scope puts the white balance back");
    expect(recipes_development_begin(&files[B]) == 0, "a development begins");
    recipes_development_end();
    none_counted("a development");

    recipes_qfn_preview(B);
    expect(recipes_recall_commit(B) == 0 && current == B, "a preview is accepted");
    none_counted("accepting B");
    expect(recipes_live_is_current(), "edits are B's after accepting");
    return failures != 0;
}
