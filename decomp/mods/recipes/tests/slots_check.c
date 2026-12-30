/* A C slot always works: whatever is wrong with its file, choosing it gives
 * the camera's own C slot. The real catalog, preview, selection and AUTO-UPDATE
 * gate run here on a fake SD card, through every way a slot is chosen: Q and
 * Fn's preview, a choice without one (a control, DISPOSABLE) and the menu's
 * SELECT AS CURRENT. */
#include <stdio.h>
#include <stdlib.h>
#include "../card.c"
#include "../preview.c"
#include "../select.c"
#include "../live_current.c"

/* ---- The SD card ------------------------------------------------------- */
/* C1 and C4 have good files. C2's is missing, C3's is damaged, C5's has an
 * unsupported version, C6's went away after the listing and C7 has none. */
static const struct { const char *file, *text; } on_card[] = {
    {"A.JSN", "10"}, {"BAD.JSN", "damaged"}, {"D.JSN", "40"}, {"NEW.JSN", "version"}, {"IO.JSN", 0}};
#define ON_CARD ((int)(sizeof on_card / sizeof on_card[0]))
static const char *const assigned[7] = {"A.JSN", "GONE.JSN", "BAD.JSN", "D.JSN", "NEW.JSN", "IO.JSN", ""};
enum { C1, C2, C3, C4, C5, C6, C7, NONE };
static int card_in, repaired, put_back, reads, saves, writes;
static int failing;         /* the next reads get no answer from the SD card */
static const char *failing_file;   /* only this file's, or every file's */
static int failure = FM_CARDIO_TIMED_OUT;
static int asleep;          /* the camera cannot say yet whether it is the same SD card */
int host_mode = 3, host_hidden;

static struct FM_CardioJob *issued;
struct FM_CardioJob *volatile FM_cardioActive;
volatile int FM_cardioPublishing;
volatile unsigned int FM_cardioJobs;
int FM_Cardio_busy(void) { return issued != 0; }
int FM_Cardio_ready(void) { return card_in && !asleep; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return card_in && !asleep; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium medium)
{ return !medium || asleep ? FM_CARDIO_NO_MEDIUM : card_in ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_STALE_MEDIUM; }
void FM_Cardio_watchFolder(struct FM_CardioFolder *folder, void (*read_again)(struct FM_CardioFolder *)) { (void)folder; (void)read_again; }
void FM_Cardio_abandon(struct FM_CardioJob *j) { j->state = FM_CARDIO_FAILED; FM_cardioActive = 0; issued = 0; }
static int begin(struct FM_CardioJob *j, int state)
{ if (issued) return -1; j->state = FM_CARDIO_BUSY; FM_cardioActive = issued = j; j->count = state; return 0; }
static int outcome;
int FM_Cardio_list(struct FM_CardioJob *j, const char *folder, const char *pattern, struct FM_CardioEntry *out, int capacity)
{
    int i, n = strcmp(folder, FM_RecipeFolder_path(FM_RECIPE_CSETTING)) ? 0 : ON_CARD;
    (void)pattern; (void)capacity;
    if (begin(j, 0)) return -1;
    memset(out, 0, sizeof *out * ON_CARD);
    for (i = 0; i < n; ++i) strcpy(out[i].name, on_card[i].file);
    j->count = j->seen = n; outcome = FM_CARDIO_DONE;
    return 0;
}
int FM_Cardio_read(struct FM_CardioJob *j, const char *folder, const char *name, char *buffer, int size)
{
    int i; const char *text = 0;
    (void)size;
    if (begin(j, 0)) return -1;
    ++reads;
    for (i = 0; i < ON_CARD; ++i) if (!strcmp(on_card[i].file, name)) text = on_card[i].text;
    if (repaired && !strcmp(name, "BAD.JSN")) text = "30";
    if (put_back && !strcmp(name, "GONE.JSN")) text = strcmp(folder, FM_RecipeFolder_path(FM_RECIPE_CSETTING)) ? "20" : 0;
    outcome = text ? FM_CARDIO_DONE : FM_CARDIO_FAILED;
    j->status = text ? 0 : FM_CARDIO_MISSING;       /* stock's answer for a file that is not there */
    if (failing && (!failing_file || !strcmp(failing_file, name))) { --failing; text = 0; outcome = FM_CARDIO_FAILED; j->status = failure; }
    strcpy(buffer, text ? text : ""); j->length = (int)strlen(buffer);
    return 0;
}
/* What the last write would put back if the SD card refused it, and whether it held power-off. */
static char written_file[16], written_over[16];
static int refused, write_held;
int FM_Cardio_replace(struct FM_CardioJob *j, FM_CardioMedium medium, const char *folder, const char *name, char *text,
                      int length, const char *previous, int previous_length)
{
    (void)medium; (void)folder; (void)text; (void)length;
    if (begin(j, 0)) return -1;
    ++writes; write_held = save_ticket.open;
    snprintf(written_file, sizeof written_file, "%s", name);
    snprintf(written_over, sizeof written_over, "%.*s", previous_length, previous);
    outcome = refused ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    if (refused) j->status = FM_CARDIO_WRITE_FAILED;
    return 0;
}
/* Power-off: the SD card's close has begun, and waits while a ticket is open. */
static int closing;
int FM_SdCardTicket_open(struct FM_SdCardTicket *ticket) { if (!closing) ticket->open = 1; return ticket->open; }
void FM_SdCardTicket_close(struct FM_SdCardTicket *ticket) { ticket->open = 0; }
int FM_SdCardHold_active(void) { return closing; }
struct x70_settings_runtime x70_settings_runtime;
int FM_Cardio_delete(struct FM_CardioJob *j, FM_CardioMedium medium, const char *a, const char *b) { (void)j; (void)medium; (void)a; (void)b; abort(); }

/* ---- SETTINGS.JSN: the slot map ---------------------------------------- */
static struct recipes_slots stored;
static int settings_answer = 1;
int FM_SettingsRequestRefresh(struct x70_settings_file *const owners[], unsigned int count)
{ (void)owners; (void)count; if (settings_answer > 0) recipes_slots = stored; return 0; }
int FM_SettingsRefreshStatus(const struct x70_settings_file *f) { (void)f; return settings_answer; }
int x70_settings_start(struct x70_settings_file *f, int ms) { (void)f; (void)ms; return 0; }
int x70_settings_register(struct x70_settings_file *f, int ms) { (void)f; (void)ms; return 0; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *f, struct FM_NativeSettingsTicket *t)
{ (void)f; (void)t; ++saves; if (card_in) stored = recipes_slots; }
void FM_NativeSettingsReleaseTicket(struct FM_NativeSettingsTicket *t) { (void)t; }
struct FM_SettingsTicketResult FM_NativeSettingsAskTicket(const struct FM_NativeSettingsTicket *t)
{ struct FM_SettingsTicketResult saved = {.state = FM_SETTINGS_SAVE_SAVED}; (void)t; return saved; }
bool json_parse_settings_recipes_with_len(const char *t, size_t n, settings_recipes_t *out)
{ (void)t; (void)n; (void)out; return 0; }
int json_emit_settings_recipes(const settings_recipes_t *v, const settings_recipes_t *flags, struct x70_json_writer *w)
{ (void)v; (void)flags; (void)w; return 0; }

/* ---- Recipes and the live settings -------------------------------------- */
/* One value stands for the live settings: a recipe's own (10, 30, 40), the
 * camera's own C1..C7 (101..107), or what the user left (1). */
static int live, base, kept, auto_update_saw, noticed, applying;
struct shared_ui_input_settings ui_input_settings;
unsigned char ui_input_base_snapshot[sizeof ui_input_settings], preview_selected_custom;
int recipes_menu_load_requests, recipes_leave_state, recipes_leave_applying, recipes_leave_result;
static void commit(int value) { live = value; auto_update_saw += recipes_live_is_current(); }
int recipes_applying(void) { return applying; }
int recipes_apply_preview(const struct recipe *r) { applying = 1; commit(r->values[0]); applying = 0; return 0; }
int recipes_apply(const struct recipe *r, struct recipes_report *p) { (void)p; recipes_apply_preview(r); kept = live; return 0; }
int recipes_apply_stock(int slot, int persist)
{ applying = 1; commit(100 + slot); applying = 0; if (persist) kept = live; return 0; }
void recipes_persist_live_choices(void) { kept = live; }
unsigned int recipes_white_balance(void) { return 0; }
void recipes_commit_white_balance(unsigned int key) { (void)key; }
int recipes_capture(struct recipe *r, const char *n, struct recipes_report *p)
{ (void)p; memset(r, 0, sizeof *r); strcpy(r->name, n); r->values[0] = live; return 0; }
void ui_update_setting_value_snapshot(unsigned int page, unsigned int setting) { (void)setting; if (page == 1) base = live; }
void ui_backup_snapshot_active_body_forward(void) {}
void ui_copy_input_snapshot(void *to, const void *from) { (void)to; (void)from; }
void ui_input_swap_state(int state) { (void)state; }
void ui_restore_backup_body_and_input_snapshot(void) { commit(base); }
/* A choice is applied while its list is still open. Publishing the settings
 * then makes stock return from Fn to an empty SHOOTING MENU (X-E2S). */
static void check(int ok, const char *what);
static int choosing, published_early;
int ui_apply_record_params_after_avout(void) { published_early += choosing; return 0; }
static int choose_notify(unsigned int selected, RecipesSelectionDone done)
{
    int rc;
    choosing = 1;
    rc = recipes_recall_commit_notify(selected, done);
    choosing = 0;
    check(!published_early, "a choice publishes nothing before its list closes");
    published_early = 0;
    return rc;
}
static int choose(unsigned int selected) { return choose_notify(selected, 0); }
void x70_stock_choice_capture(x70_stock_choice_snapshot *s, int custom) { (void)s; (void)custom; }
int x70_stock_choice_restore(const x70_stock_choice_snapshot *s, int custom, int persist)
{ (void)s; (void)custom; (void)persist; return 0; }
void FM_CustomSettings_snapshot(struct FM_CustomSnapshot *s, enum FM_CustomScope scope) { (void)s; (void)scope; }
void FM_CustomSettings_apply(const struct FM_CustomValues *v, int persist, enum FM_CustomScope scope)
{ (void)v; (void)persist; (void)scope; }
void FM_CustomSettings_restore(const struct FM_CustomSnapshot *s) { (void)s; }
void recipes_notice(int result) { noticed = result; }

int recipes_parse(struct recipe *r, const char *t, int n, struct recipes_report *p)
{
    (void)n; (void)p; memset(r, 0, sizeof *r); strcpy(r->name, "A RECIPE"); r->values[0] = atoi(t);
    return r->values[0] ? 0 : -22;
}
int recipes_summary(const char *t, int length, struct FM_RecipeSummary *out)
{ (void)t; (void)length; memset(out, 0, sizeof *out); strcpy(out->name, "A RECIPE"); return 0; }
int FM_RecipePlaces_decode(const char *t, int n, settings_recipes_t *p) { (void)t; (void)n; (void)p; return -22; }
char *FM_RecipePlaces_slot(settings_recipes_t *p, int slot) { (void)slot; return p->c1; }
int recipes_current(void) { return recipes_status.current; }
void recipes_unselect(void) { recipes_cache_current(-1); recipes_status.active = recipes_slots.active = 0; }
int recipes_differences(int index, struct recipe_fields *f) { (void)index; if (f) FM_BITS_ZERO(*f); return 0; }
int recipes_save_changes(void) { return 0; }
int recipes_slot(int index)
{
    int i;
    for (i = 0; index >= 0 && index < recipes_status.count && i < 7; ++i)
        if (!strcmp(recipes_slots.file[i], recipes_files[index].file)) return i + 1;
    return 0;
}
int recipes_slot_file(int slot) { return slot >= 1 && slot <= 7 ? recipes_find_file(recipes_slots.file[slot - 1]) : -1; }

/* ---- The rest of the mod and stock --------------------------------------- */
int recipes_recall_value, recipes_recall_preview;
unsigned short ui_current_operation_status[1] = {4};
struct recipes_mark_set recipes_hidden_files;
struct x70_settings_file recipes_marks_settings;
unsigned int FM_Critical_localEnter(void) { return 0; }
void FM_Critical_localLeave(unsigned int state) { (void)state; }
int FM_Work_schedule(const FM_Work *w) { (void)w; return 0; }
int FM_Work_scheduleAfter(const FM_Work *w, unsigned int ms) { (void)w; (void)ms; return 0; }
int FM_CardioPace_register(struct FM_CardioPacer *p) { (void)p; return 0; }
int FM_Films_lookup(const char *name) { (void)name; return -1; }
int recipes_author_id(const char *a) { (void)a; return 0; }
int recipes_film_code(const struct recipe *r) { (void)r; return -1; }
int recipes_filename(const char *n, int s, char out[13]) { (void)n; (void)s; strcpy(out, "SAVED.JSN"); return 0; }
int recipes_stock_default(int slot) { (void)slot; return 1; }
int recipes_capture_stock(struct recipe *r, const char *n, int s) { (void)r; (void)n; (void)s; return 0; }
int recipes_write_stock(const struct recipe *r, int s) { (void)r; (void)s; return 0; }
int recipes_format(const struct recipe *r, char *o, int c) { (void)r; (void)c; strcpy(o, "99"); return 2; }
int recipes_format_copy(const struct recipe *r, const char *s, const char *f, char *o, int c)
{ (void)r; (void)s; (void)f; (void)o; (void)c; return 0; }
/* format.c refuses a source it cannot parse. */
int recipes_format_file(const struct recipe *r, const char *s, char *o, int c)
{ (void)r; (void)c; if (!atoi(s)) return -22; strcpy(o, "99"); return 2; }
int recipes_rename_file(const char *s, const char *n, char *o, int c) { (void)s; (void)n; (void)o; (void)c; return 0; }
void recipes_remix_name(char *o, const char *n) { strcpy(o, n); }
int recipes_hidden_set(int i, int h) { (void)i; (void)h; return 0; }
void recipes_marks_clear(void) {}
int recipes_marks_forget(const char *f) { (void)f; return 0; }
int recipes_marks_named(const char *f) { (void)f; return 0; }
int recipes_marks_pending(void) { return 0; }
void recipes_marks_poll(void) {}
void recipes_marks_prune(void) {}
void recipes_marks_refresh(int l) { (void)l; }
void recipes_marks_save(void) {}
int recipes_marks_save_pending(void) { return 0; }
int recipes_leave_reviewing(void) { return 0; }
int recipes_leave_pending(void) { return 0; }
int recipes_leave_file(int index, RecipesSelectionDone done) { (void)index; (void)done; return 0; }
void recipes_leave_poll(void) { recipes_select_poll(); }
int recipes_menu_pending(void) { return recipes_select_pending(); }
void recipes_menu_poll(void) {}
void recipes_menu_refresh(void) {}
void recipes_repair_preview_effect(void) {}

/* ---- Time: the recipes timer, the SD card and the UI task ---------------- */
static void (*posted[4])(void);
int x70_menu_post(void (*work)(void))
{ int i; for (i = 0; i < 4; ++i) if (!posted[i]) { posted[i] = work; return 0; } return -1; }
static void turn(void)
{
    int i;
    if (issued) { struct FM_CardioJob *j = issued; issued = 0; FM_cardioActive = 0; j->state = outcome; }
    recipes_tick();
    for (i = 0; i < 4; ++i) if (posted[i]) { void (*work)(void) = posted[i]; posted[i] = 0; work(); }
}
static void settle(void) { int i; for (i = 0; i < 100; ++i) turn(); }
static int failures;
static const char *test;
static void check(int ok, const char *what)
{ if (!ok) { printf("FAIL %s: %s (live %d, result %d, current %d, active %d)\n", test, what, live,
                    recipes_status.result, recipes_status.current, recipes_status.active); ++failures; } }
static void power_on(const char *name, int card)
{
    test = name; card_in = card;
    issued = 0; FM_cardioActive = 0; memset(posted, 0, sizeof posted);
    session = preview_waiting = preview_posted = 0; pending_select = -1; pending_slot = pending_posted = 0; waiting_file[0] = 0;
    recipes_boot();
}
static void start(const char *name, int card)
{
    int i;
    memset(&stored, 0, sizeof stored); stored.stock_imported = 1;
    for (i = 0; i < 7; ++i) strcpy(stored.file[i], assigned[i]);
    live = kept = 1; repaired = put_back = noticed = saves = writes = failing = refused = closing = 0; failing_file = 0; failure = FM_CARDIO_TIMED_OUT; asleep = 0; settings_answer = 1;
    power_on(name, card);
    settle();
    auto_update_saw = 0;
}

static int unusable(int slot) { return slot == C2 || slot == C3 || slot == C5 || slot == C6; }
static void camera_slot_is_used(int slot, int notice)
{
    check(live == 101 + slot && kept == live, "the camera's own slot is applied and kept");
    check(recipes_current() == -1 && !recipes_loaded_file[0], "no recipe is CURRENT");
    check(recipes_status.active == slot + 1 && stored.active == (card_in ? slot + 1 : 0), "the slot is in use, and saved");
    check(!stored.current[0], "the saved CURRENT is none");
    check(noticed == notice, notice ? "FILE ERROR says that the file was not used" : "nothing is reported");
    check(!strcmp(stored.file[slot], assigned[slot]), "the slot keeps its file");
    check(!auto_update_saw, "AUTO-UPDATE counts none of it as the user's edits");
}
static void every_unusable_file(void)
{
    int slot;
    for (slot = C1; slot < NONE; ++slot) {
        const int notice = unusable(slot) ? -4 : 0;
        int before;
        char name[64];
        if (slot == C1 || slot == C4) continue;
        snprintf(name, sizeof name, "C%d with a preview", slot + 1);
        start(name, 1);
        check(choose(C1) == 0 && live == 10, "C1's recipe is in use first");
        auto_update_saw = 0;
        recipes_qfn_preview(slot); settle();
        check(live == 101 + slot && kept == 10, "the preview shows the camera's own slot and keeps nothing");
        check(!recipes_live_is_current(), "an edit now is not C1's");
        before = reads; settle(); settle();
        check(reads == before && !recipes_preview_waiting() && !pending(), "the file is not read again and again");
        recipes_qfn_cancel();
        check(live == 10 && recipes_current() == recipes_slot_file(1), "BACK puts C1's recipe back");
        recipes_qfn_preview(slot); settle();
        check(choose(slot) == 0, "the choice is accepted");
        camera_slot_is_used(slot, notice);

        snprintf(name, sizeof name, "C%d without a preview", slot + 1);
        start(name, 1);
        check(choose(slot) == 0, "the choice is accepted");
        settle();
        camera_slot_is_used(slot, notice);

        if (!notice || slot == C2) continue;
        snprintf(name, sizeof name, "C%d by SELECT AS CURRENT", slot + 1);
        start(name, 1);
        check(recipes_select(recipes_slot_file(slot + 1)) == 0, "the selection is accepted");
        settle();
        camera_slot_is_used(slot, notice);
    }
}
static int told;
static void done(int result) { told = result; }
static void a_caller_is_told(void)
{
    start("DISPOSABLE starts a roll on C6, not read yet", 1); told = 99;
    check(choose_notify(C6, done) == 0, "the request is accepted");
    settle();
    check(told == 0, "the caller hears that the slot is in use");
    camera_slot_is_used(C6, -4);
}
/* A read that gets no answer says nothing about the file. */
static void a_read_without_an_answer(void)
{
    int before;
    start("C4's good file, evicted, and the SD card fails twice", 1);
    recipes_documents[3].valid = 0; failing = 2; failing_file = "D.JSN";
    check(choose(C4) == 0, "the choice is accepted"); settle();
    check(live == 40 && recipes_current() == recipes_slot_file(4) && !noticed, "the recipe is applied by the later read");

    start("the SD card keeps failing for C4's good file", 1);
    recipes_documents[3].valid = 0; failing = 1000; failing_file = "D.JSN"; before = reads;
    check(choose(C4) == 0, "the choice is accepted"); settle();
    check(live == 1 && !recipes_status.active && noticed == -4, "FILE ERROR, and never the camera's own slot");
    check(reads == before + 3 && !recipes_select_pending(), "the reads are bounded");
    recipes_load(recipes_slot_file(4)); settle();
    check(reads == before + 3, "background work leaves the file alone");
    recipes_qfn_preview(C4); settle(); settle();
    check(live == 1 && reads == before + 6, "a preview keeps the entry settings, and its reads are bounded");
    check(!recipes_preview_waiting() && !pending(), "nothing keeps running for it");
    recipes_qfn_cancel();
    failing = 0; noticed = 0;
    check(choose(C4) == 0, "it is chosen again"); settle();
    check(live == 40 && recipes_current() == recipes_slot_file(4) && !noticed, "the recipe is applied");

    start("C2's file is put back, and the SD card fails", 1);
    put_back = 1; failing = 1000;
    check(choose(C2) == 0, "the choice is accepted"); settle();
    check(live == 1 && noticed == -4, "never the camera's own slot");
    failing = 0;
    check(choose(C2) == 0, "it is chosen again"); settle();
    check(live == 20, "the recipe is applied");

    start("the SD card fails during the power-on load", 1);
    failing = 1000; power_on(test, 1); settle();
    check(recipes_slot_state(4) == RECIPES_SLOT_UNREAD, "C4's file counts as not read");
    failing = 0; live = kept = 1;
    recipes_qfn_preview(C4); settle();
    check(live == 40, "showing C4 reads its recipe");

    start("SETTINGS.JSN cannot be read", 1);
    settings_answer = -5; power_on(test, 1);
    for (before = 0; before < 20; ++before) settle();
    check(slots_loaded && recipes_slot_state(4) == RECIPES_SLOT_WAITS, "no slot counts as empty");
    check(choose(C4) == -1 && live == 1, "PLEASE WAIT, never the camera's own slot");
    settings_answer = 1; settle();
    check(choose(C4) == 0 && live == 40, "that choice read the slots again");
}
/* The file is used again as soon as the SD card has it, without a restart. */
static void files_that_come_back(void)
{
    start("C2's file is put back", 1);
    check(choose(C2) == 0, "the camera's own C2 is chosen"); settle();
    check(live == 102, "and used");
    put_back = 1;
    check(choose(C2) == 0, "C2 is chosen again"); settle();
    check(live == 20 && recipes_current() == recipes_slot_file(2) && recipes_status.active == 2, "the recipe is used");
    check(recipes_files[recipes_slot_file(2)].folder == 1 && recipes_status.count == ON_CARD + 1, "it is in the catalog once");

    start("C2's file is put back, by Q and Fn", 1);
    recipes_qfn_preview(C2); settle();
    check(live == 102, "the preview shows the camera's own C2");
    put_back = 1; recipes_qfn_preview(C4); recipes_qfn_preview(C2); settle();
    check(live == 20, "the next one shows the recipe");
    check(choose(C2) == 0 && kept == 20, "OK uses it");

    start("C3's file is repaired", 1);
    check(choose(C3) == 0, "the camera's own C3 is chosen"); settle();
    check(live == 103, "and used");
    repaired = 1;
    check(choose(C3) == 0, "C3 is chosen again"); settle();
    check(live == 30 && recipes_current() == recipes_slot_file(3), "the recipe is used");

    start("another SD card with a good C3", 1);
    choose(C3); settle();
    card_in = 0; turn(); repaired = 1; card_in = 1; settle();
    check(choose(C3) == 0 && live == 30, "the recipe is used");
}
static void readable_files(void)
{
    start("a readable file", 1);
    recipes_qfn_preview(C4); settle();
    check(live == 40 && kept == 1, "the preview shows the recipe");
    check(choose(C4) == 0 && live == 40 && kept == 40, "the recipe is applied");
    check(recipes_current() == recipes_slot_file(4) && !noticed, "it is CURRENT, and nothing is reported");
}
/* Issue 5288: C1 ended in FILE ERROR after the dial passed damaged slots. */
static void a_good_slot_after_unusable_ones(void)
{
    int slot, turns;
    for (slot = C2; slot <= C6; ++slot) {
        if (!unusable(slot)) continue;
        for (turns = 0; turns < 8; ++turns) {       /* C1 is pressed at every point of the other file's read */
            int i;
            start("C1 after passing an unusable slot", 1);
            recipes_qfn_preview(slot);
            for (i = 0; i < turns; ++i) turn();
            check(recipes_slot_state(1) == RECIPES_SLOT_RECIPE, "the other file's read does not hold C1 up");
            recipes_qfn_preview(C1);
            check(live == 10, "C1's recipe shows at once");
            for (i = 0; i < turns / 2; ++i) turn();
            check(choose(C1) == 0, "C1 is accepted"); settle();
            check(live == 10 && recipes_current() == recipes_slot_file(1), "C1's recipe is used");
            check(!noticed && !recipes_status.result, "no FILE ERROR");
        }
    }
}
/* A read that a sleep cut off says nothing about the file, however often. */
static void a_sleep_during_a_read(void)
{
    start("the camera sleeps while C2's file is looked for", 1);
    put_back = 1; failing = 10; failure = FM_CARDIO_INTERRUPTED;
    check(choose(C2) == 0, "the choice is accepted"); settle();
    check(!failing && live == 20 && kept == 20, "C2's recipe is applied");
    start("the camera sleeps while C4's file is read", 1);
    recipes_documents[3].valid = 0; failing = 10; failing_file = "D.JSN"; failure = FM_CARDIO_INTERRUPTED;
    check(choose(C4) == 0, "the choice is accepted"); settle();
    check(!failing && live == 40 && kept == 40, "C4's recipe is applied");
    start("the camera has just woken up", 1);
    asleep = 1;
    check(recipes_slot_state(4) == RECIPES_SLOT_RECIPE, "C4 still has its recipe");
    recipes_documents[3].valid = 0;
    check(choose(C4) < 0 && live == 1, "never the camera's own slot instead"); settle();
    asleep = 0; settle();
    check(choose(C4) == 0, "with the SD card back the choice is accepted"); settle();
    check(live == 40 && kept == 40, "and the recipe is applied");
}
static void a_file_repaired_under_the_preview(void)
{
    start("the file is repaired while the camera's own slot is shown", 1);
    recipes_qfn_preview(C3); settle();
    check(live == 103 && !recipes_live_is_current(), "the preview shows the camera's own slot");
    repaired = 1; recipes_list_files(); settle();
    check(choose(C3) == 0, "the choice is accepted"); settle();
    check(live == 30 && kept == 30, "OK applies the recipe, not the values shown");
    check(recipes_current() == recipes_slot_file(3), "it is CURRENT");
    start("a missing file with no recipe in use", 1);
    recipes_qfn_preview(C2); settle();
    check(!recipes_live_is_current(), "the shown slot is not CURRENT");
}
static void other_tiles_edits(void)
{
    start("another Q tile edits the previewed camera slot", 1);
    recipes_qfn_preview(C3); settle();
    live = 77;
    check(choose(C3) == 0 && live == 77 && kept == 77, "the edit stays");
}
/* AUTO-UPDATE CURRENT and the saves after the camera's own slot was used. */
static void no_edit_reaches_an_unusable_file(void)
{
    static const struct recipe edit = {.name = "AN EDIT"};
    int slot, index;
    for (slot = C2; slot <= C6; ++slot) {
        if (!unusable(slot)) continue;
        start("edits after the camera's own slot", 1);
        recipes_auto_update = 1;
        check(choose(slot) == 0, "the choice is accepted"); settle();
        /* What setting_applied and auto_update_apply (settings.c) ask before they save. */
        check(recipes_current() < 0, "AUTO-UPDATE has no file to save into");
        index = recipes_slot_file(slot + 1);
        if (index >= 0) {
            check(!recipes_recipe(index) && recipes_load(index) == -4, "nor values to save");
            check(recipes_write(index, &edit) == -4, "a save is refused"); settle();
            check(recipes_update_file(index) == -4, "and so is SAVE CHANGES"); settle();
            recipes_files[index].unreadable = 0;
            check(recipes_write(index, &edit) == 0, "a file damaged since its last read"); settle();
            check(recipes_status.result < 0, "is refused when the save reads it");
        }
        check(!writes, "nothing is written");
    }
    start("edits of a good recipe", 1);
    choose(C4);
    check(recipes_write(recipes_slot_file(4), &edit) == 0, "are saved"); settle();
    check(writes == 1, "once");
}
static void saves_the_sd_card_refuses(void)
{
    static const struct recipe edit = {.name = "AN EDIT", .values = {99}};
    int index;
    start("a refused save of a good recipe", 1);
    choose(C4); settle();
    index = recipes_slot_file(4); refused = 1;
    check(recipes_write(index, &edit) == 0, "the save starts"); settle();
    check(writes == 1 && !strcmp(written_over, "40"), "the old text can be put back");
    check(recipes_status.result == -4 && !save_ticket.open, "FILE ERROR, and power-off waits no longer");
    check(recipes_recipe(index) && recipes_recipe(index)->values[0] == 40, "the slot keeps the old recipe");

    start("a save over a file that was damaged", 1);
    check(choose(C3) == 0, "the camera's own C3 is chosen"); settle();
    index = recipes_slot_file(3); repaired = 1;
    check(recipes_request(index) == 0, "the file is read again"); settle();
    refused = 1;
    check(recipes_write(index, &edit) == 0, "and can be saved"); settle();
    check(writes == 1 && write_held && !strcmp(written_file, "BAD.JSN") && !strcmp(written_over, "30"), "with its text to put back");
    check(recipes_status.result == -4, "a refused save is reported");
    refused = 0;
    check(recipes_write(index, &edit) == 0, "a later save"); settle();
    check(writes == 2 && !recipes_status.result && recipes_recipe(index)->values[0] == 99, "is kept");

    start("the settings saved into the damaged file's slot", 1);
    check(choose(C3) == 0, "the camera's own C3 is chosen"); settle();
    refused = 1;
    check(recipes_create("NEW", 0, 3) == 0, "the save starts"); settle();
    check(writes == 1 && write_held && !strcmp(written_file, "SAVED.JSN"), "in a new file");
    check(recipes_status.result == -4 && !strcmp(recipes_slots.file[C3], "BAD.JSN"), "refused, C3 keeps its file");
    refused = 0;
    check(recipes_create("NEW", 0, 3) == 0, "saved again"); settle();
    check(!recipes_status.result && !strcmp(recipes_slots.file[C3], "SAVED.JSN"), "C3 has the new file");
    check(recipes_slot_state(3) == RECIPES_SLOT_RECIPE && !save_ticket.open, "and can be used");
}
static void power_off(void)
{
    static const struct recipe edit = {.name = "AN EDIT", .values = {99}};
    int slot;
    for (slot = C2; slot <= C4; ++slot) {
        start("power-off while a slot's file is read", 1);
        if (slot == C4) cache_clear();
        check((slot == C2 ? recipes_request_slot(slot + 1) : recipes_request(recipes_slot_file(slot + 1))) == 0, "the read starts");
        check(!save_ticket.open, "a read does not hold the SD card's close");
        closing = 1; reads = 0; settle();
        check(!reads, "nor goes on during it");
    }
    start("power-off during a save", 1);
    check(recipes_write(recipes_slot_file(4), &edit) == 0 && save_ticket.open, "the close waits");
    closing = 1; settle();
    check(writes == 1 && write_held && !recipes_status.result, "the save is finished");
    check(!save_ticket.open, "and the SD card can close");
    check(recipes_write(recipes_slot_file(4), &edit) == -4, "a later save is refused"); settle();
    check(writes == 1 && !recipes_status.busy, "and writes nothing");
}
static void while_loading(void)
{
    int slot;
    start("while the files load", 0);
    card_in = 1; live = kept = 1;
    for (slot = C1; slot < NONE; ++slot) {
        check(recipes_slot_state(slot + 1) == RECIPES_SLOT_WAITS, "the slot waits before the SD card is seen");
        check(choose(slot) == -1 && live == 1, "PLEASE WAIT, never the camera's own slot");
    }
    turn(); turn(); turn();
    recipes_qfn_preview(C4);
    check(live == 1, "a preview shows nothing yet");
    settle();
    check(live == 40, "the preview applies the recipe once it is read");
    recipes_qfn_cancel();
    check(live == 1, "BACK puts the entry settings back");
    recipes_list_files();
    check(choose(C2) == -1, "a missing file is not judged while the folders are read");
    settle();
    operation = OP_RELIST; step = START; turn();
    check(!recipes_status.busy && recipes_slot_state(1) == RECIPES_SLOT_WAITS, "nor while a listing is repeated");
}
static void without_an_sd_card(void)
{
    int slot;
    for (slot = C1; slot < NONE; ++slot) {
        start("no SD card", 0);
        memset(&stored, 0, sizeof stored);
        recipes_qfn_preview(slot);
        check(live == 101 + slot && kept == 1, "the preview shows the camera's own slot");
        check(choose(slot) == 0 && live == 101 + slot && kept == live, "and OK keeps it");
        check(recipes_status.active == slot + 1 && !noticed, "the slot is in use, and nothing is reported");
        check(!saves, "no SD card's settings are written");
    }
    start("the SD card is removed", 1);
    check(choose(C1) == 0 && live == 10, "C1's recipe is in use");
    card_in = 0; turn();
    check(recipes_status.active == 0, "no slot is marked in use");
    check(choose(C1) == 0 && live == 101, "C1 is the camera's own now");
}
static void after_the_next_power_on(void)
{
    start("the next power on", 1);
    check(choose(C1) == 0, "C1's recipe is in use first");
    check(choose(C3) == 0, "the camera's own C3 is chosen"); settle();
    power_on("the next power on", 1); settle();
    check(recipes_current() == -1 && recipes_status.active == 3 && recipes_recall_value == C3, "C3 is in use, not C1's recipe");
    repaired = 1; power_on("the next power on, with the file repaired", 1); settle();
    check(recipes_current() == -1 && !recipes_status.active && recipes_recall_value == NONE, "the live settings are not its recipe's");
    check(choose(C3) == 0 && live == 30 && recipes_current() == recipes_slot_file(3), "C3 loads the recipe");
}

int main(void)
{
    every_unusable_file();
    a_caller_is_told();
    readable_files();
    a_good_slot_after_unusable_ones();
    a_read_without_an_answer();
    files_that_come_back();
    a_sleep_during_a_read();
    a_file_repaired_under_the_preview();
    other_tiles_edits();
    no_edit_reaches_an_unusable_file();
    saves_the_sd_card_refuses();
    power_off();
    while_loading();
    without_an_sd_card();
    after_the_next_power_on();
    return failures != 0;
}
