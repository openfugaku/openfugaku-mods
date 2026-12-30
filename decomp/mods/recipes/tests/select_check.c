/* Host check of ../select.c: a SELECT pressed while the SD card is busy.
 * The card here holds one loaded file besides CURRENT, as card.c does. */
#include <stdio.h>
#include <string.h>
#include "x70_menu.h"
#include "../recipes.h"

struct recipes_status recipes_status;
struct recipes_file recipes_files[RECIPES_FILES_MAX];
int recipes_auto_update, recipes_leave_applying;

static struct recipe values[4];
static int loading, resident, applied, requests;
static void (*posted)(void);

int recipes_current(void) { return recipes_status.current; }
const struct recipe *recipes_recipe(int index)
{ return index >= 0 && (index == resident || index == recipes_status.current) ? &values[index] : 0; }
int recipes_request(int index)
{
    if (recipes_status.busy) return -1;
    ++requests;
    recipes_status.busy = 1;
    loading = index;
    return 0;
}
int recipes_apply(const struct recipe *r, struct recipes_report *report)
{ (void)report; applied = (int)(r - values); return 0; }
void recipes_accept_file(int index, int slot) { (void)slot; recipes_status.current = index; }
/* No C slot holds these files; slots_check.c covers the ones that do. */
int recipes_slot(int index) { (void)index; return 0; }
enum recipes_slot_state recipes_slot_state(int slot) { (void)slot; return RECIPES_SLOT_EMPTY; }
int recipes_recall_stock(int slot) { (void)slot; return -4; }
int recipes_request_slot(int slot) { (void)slot; return -4; }
int recipes_slot_file(int slot) { (void)slot; return -1; }
void recipes_notice(int result) { (void)result; }
void recipes_wake(void) {}
int recipes_differences(int index, struct recipe_fields *fields) { (void)index; (void)fields; return 0; }
int recipes_preview_selection(void) { return -1; }
int recipes_preview_changes(struct recipe_fields *fields) { (void)fields; return 0; }
int recipes_leave_reviewing(void) { return 0; }
int recipes_leave_pending(void) { return 0; }
int recipes_leave_file(int index, RecipesSelectionDone done) { (void)index; (void)done; return 0; }
int recipes_save_changes(void) { return 0; }
int x70_menu_post(void (*fn)(void)) { posted = fn; return 0; }

static int failures;
static const char *test;
static void check(int ok, const char *what)
{
    if (!ok) { printf("FAIL %s: %s\n", test, what); ++failures; }
}

enum { A, B, D };
static void start(const char *name)
{
    test = name;
    memset(&recipes_status, 0, sizeof recipes_status);
    recipes_status.count = 3;
    recipes_status.current = A;
    strcpy(recipes_files[A].file, "A.JSN");
    strcpy(recipes_files[B].file, "B.JSN");
    strcpy(recipes_files[D].file, "D.JSN");
    loading = resident = applied = -1;
    requests = 0;
    posted = 0;
}
static void card_failed(void) { recipes_status.busy = 0; recipes_status.result = -4; }
static void card_done(void)
{
    recipes_status.busy = 0;
    recipes_status.result = 0;
    resident = loading;
}
/* The recipes timer runs again only while something is pending. */
static void timer(void) { if (recipes_select_pending()) recipes_select_poll(); }
static void ui_task(void)
{
    void (*fn)(void) = posted;
    posted = 0;
    if (fn) fn();
}

static void during_its_own_load(void)
{
    start("SELECT during its own load");
    check(recipes_request(B) == 0, "opening the setting loads its file");
    check(recipes_select(B) == 0, "the press is accepted");
    check(recipes_current() == A && applied == -1, "nothing applies before the load ends");
    timer();
    check(!posted, "the timer posts nothing while the SD card is busy");
    card_done();
    check(recipes_select_pending(), "the timer keeps running for it");
    timer();
    ui_task();
    check(recipes_current() == B && applied == B, "the file becomes CURRENT");
    check(requests == 1, "the file is read once");
    check(!recipes_select_pending(), "nothing is left pending");
}
static void during_another_load(void)
{
    start("SELECT during another file's load");
    check(recipes_request(D) == 0, "the other file loads");
    check(recipes_select(B) == 0, "the press is accepted");
    card_done();
    timer();
    ui_task();
    check(recipes_current() == A && applied == -1, "the other file is not applied");
    check(recipes_status.busy && loading == B, "its own file loads next");
    card_done();
    timer();
    ui_task();
    check(recipes_current() == B && applied == B, "its own file becomes CURRENT");
    check(!recipes_select_pending(), "nothing is left pending");
}
static void more_work_begins(void)
{
    start("more SD card work before the UI task runs");
    recipes_request(B);
    recipes_select(B);
    card_done();
    timer();
    recipes_request(D);
    ui_task();
    check(recipes_select_pending() && recipes_current() == A, "the press still waits");
    card_done();
    timer();
    ui_task();
    card_done();
    timer();
    ui_task();
    check(recipes_current() == B && applied == B, "its own file becomes CURRENT");
}
static void catalog_moves(void)
{
    start("the catalog changes while a SELECT waits");
    recipes_request(D);
    recipes_select(B);
    strcpy(recipes_files[B].file, "C.JSN");
    card_done();
    timer();
    ui_task();
    check(recipes_current() == A && applied == -1 && !recipes_status.busy, "another file is never selected in its place");
    check(!recipes_select_pending(), "nothing is left pending");
    check(recipes_select(D) == 0 && recipes_current() == D, "the next SELECT works");
}
static int told;
static void done(int result) { told = result; }
static void a_damaged_file(void)
{
    start("SELECT of a damaged file in no C slot");
    told = 99;
    check(recipes_select_notify(B, done) == 0, "the press is accepted");
    card_failed();
    timer();
    ui_task();
    check(told == -4 && recipes_current() == A && applied == -1, "FILE ERROR, and CURRENT stays");
    check(requests == 1 && !recipes_select_pending(), "the file is read once");
}

int main(void)
{
    a_damaged_file();
    during_its_own_load();
    during_another_load();
    more_work_begins();
    catalog_moves();
    return failures != 0;
}
