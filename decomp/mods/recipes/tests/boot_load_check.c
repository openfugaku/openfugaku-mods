/* The power-on load of N recipe files, on a fake clock and SD card: the real
 * card.c, the real work scheduler, and the boot pump the body links
 * (boot_load_pace.c). An SD card job takes JOB_MS; any other time that passes
 * during the load is time RECIPES waited with the SD card free. */
#include <stdio.h>
#include <stdlib.h>
#include "../card.c"
#include "fake.h"
#include "fm_input.h"

#define JOB_MS 5
/* Work runs on the stock timer's next tick, never sooner than 1 ms later. */
#define STEP_MS 2
#define FILES 110

int host_mode = 3, host_hidden;
static int card_in = 1, asleep, powering_off;
static unsigned int job_due, busy_ms, longest_wait, free_since, started, refresh_due, refresh_done;
static struct FM_CardioJob *issued;
void host_pace_start(void);
void host_pace_job_completed(const struct FM_CardJobCompleted *);
int host_pace_done(void);

/* ---- The work items of both files, for work.c's host build ------------- */
#ifdef __APPLE__
extern FM_Work works_first[] __asm("section$start$__DATA$__x70_work");
extern FM_Work works_end[] __asm("section$end$__DATA$__x70_work");
#else
extern FM_Work works_first[] __asm("__start_fm_work");
extern FM_Work works_end[] __asm("__stop_fm_work");
#endif
FM_Work *FM_Work_hostFirst(void) { return works_first; }
FM_Work *FM_Work_hostEnd(void) { return works_end; }
void FM_Work_phaseArrived(unsigned int phase);
static int register_drain(FM_WorkDrain drain, void *context) { (void)drain; (void)context; return 0; }
static int not_stopping(void) { return 0; }
static const struct FM_WorkWiring wiring = {register_drain, not_stopping};

/* ---- SD card ----------------------------------------------------------- */
struct FM_CardioJob *volatile FM_cardioActive;
volatile int FM_cardioPublishing;
struct FM_CardioPaceStatus FM_cardioPaceStatus;
volatile unsigned int FM_cardioJobs;
/* The SD card's close is not under test here (lib/cardio/tests/hold). */
int FM_SdCardTicket_open(struct FM_SdCardTicket *ticket) { ticket->open = 1; return 1; }
void FM_SdCardTicket_close(struct FM_SdCardTicket *ticket) { ticket->open = 0; }
int FM_SdCardHold_active(void) { return 0; }
int FM_Cardio_busy(void) { return FM_cardioActive != 0 || refresh_due != 0; }
int FM_Cardio_ready(void) { return card_in && !asleep; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return card_in && !asleep; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium medium)
{
    return !medium || asleep ? FM_CARDIO_NO_MEDIUM : card_in ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_STALE_MEDIUM;
}
FM_CardState FM_cardState(void) { return (FM_CardState){.present = card_in, .mounted = card_in && !asleep}; }
static struct FM_CardioFolder *watched[2];
static void (*watched_again)(struct FM_CardioFolder *);
void FM_Cardio_watchFolder(struct FM_CardioFolder *folder, void (*read_again)(struct FM_CardioFolder *))
{ watched[watched[0] != 0] = folder; watched_again = read_again; }
unsigned int FM_Cardio_mediaEpoch(void) { return !card_in; }
unsigned int FM_Cardio_mediaEpochSeen(void) { return !card_in; }
void FM_Cardio_abandon(struct FM_CardioJob *j) { j->state = FM_CARDIO_FAILED; FM_cardioActive = 0; issued = 0; }
static void request_starts(void)
{
    unsigned int waited = fake_now - free_since;
    if (host_mode != 3 || !card_in || asleep || host_hidden) { printf("a request started while RECIPES must wait\n"); exit(1); }
    if (waited > longest_wait) longest_wait = waited;
    ++started;
}
static int begin(struct FM_CardioJob *j)
{
    if (FM_Cardio_busy()) return -1;
    request_starts();
    j->state = FM_CARDIO_BUSY; ++j->generation; FM_cardioActive = issued = j; ++FM_cardioJobs;
    job_due = fake_now + JOB_MS;
    return 0;
}
int FM_Cardio_list(struct FM_CardioJob *j, const char *folder, const char *pattern,
                    struct FM_CardioEntry *out, int capacity)
{
    int i, n = strcmp(folder, FM_RecipeFolder_path(FM_RECIPE_RECIPES)) ? 0 : FILES;
    (void)pattern; (void)capacity;
    if (begin(j)) return -1;
    memset(out, 0, sizeof *out * FILES);
    for (i = 0; i < n; ++i) snprintf(out[i].name, sizeof out[i].name, "R%03d.JSN", i);
    j->count = j->seen = n;
    return 0;
}
int FM_Cardio_read(struct FM_CardioJob *j, const char *folder, const char *name, char *buffer, int size)
{
    (void)folder; (void)size;
    if (begin(j)) return -1;
    strcpy(buffer, name); j->length = (int)strlen(name);
    return 0;
}
static char written[4][64];
static int writes;
int FM_Cardio_replace(struct FM_CardioJob *j, FM_CardioMedium medium, const char *a, const char *b, char *c, int d,
                      const char *e, int f)
{
    (void)medium; (void)e; (void)f;
    if (begin(j)) return -1;
    snprintf(written[writes++ % 4], sizeof written[0], "%s/%s=%.*s", a, b, d, c);
    return 0;
}
int FM_Cardio_delete(struct FM_CardioJob *j, FM_CardioMedium medium, const char *a, const char *b) { (void)j; (void)medium; (void)a; (void)b; abort(); }

/* ---- SETTINGS.JSN's reread is another owner's job ------------------------ */
int FM_SettingsRequestRefresh(struct x70_settings_file *const owners[], unsigned int count)
{ (void)owners; (void)count; request_starts(); ++FM_cardioJobs; refresh_done = 0; refresh_due = fake_now + JOB_MS; return 0; }
int FM_SettingsRefreshStatus(const struct x70_settings_file *f) { (void)f; return (int)refresh_done; }
int x70_settings_start(struct x70_settings_file *f, int ms) { (void)f; (void)ms; return 0; }
struct x70_settings_runtime x70_settings_runtime;
int x70_settings_register(struct x70_settings_file *f, int ms) { (void)f; (void)ms; return 0; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *f, struct FM_NativeSettingsTicket *t) { (void)f; (void)t; }
void FM_NativeSettingsReleaseTicket(struct FM_NativeSettingsTicket *t) { (void)t; }
struct FM_SettingsTicketResult FM_NativeSettingsAskTicket(const struct FM_NativeSettingsTicket *t)
{ struct FM_SettingsTicketResult none = {0}; (void)t; return none; }
bool json_parse_settings_recipes_with_len(const char *t, size_t n, settings_recipes_t *out)
{ (void)t; (void)n; (void)out; return 0; }
int json_emit_settings_recipes(const settings_recipes_t *v, const settings_recipes_t *flags, struct x70_json_writer *w)
{ (void)v; (void)flags; (void)w; return 0; }

/* ---- The rest of the mod and stock --------------------------------------- */
int recipes_recall_value, recipes_recall_preview;
unsigned short ui_current_operation_status[1] = {4};
struct recipes_mark_set recipes_hidden_files;
struct x70_settings_file recipes_marks_settings;
int dispatch_elapsed_milliseconds(int since) { return (int)fake_now - since; }
int FM_Films_lookup(const char *name) { (void)name; return -1; }
int recipes_summary(const char *text, int length, struct FM_RecipeSummary *out)
{ (void)length; memset(out, 0, sizeof *out); strcpy(out->name, text); return 0; }
int FM_RecipePlaces_decode(const char *t, int n, settings_recipes_t *p) { (void)t; (void)n; (void)p; return -22; }
char *FM_RecipePlaces_slot(settings_recipes_t *p, int slot) { return slot == 1 ? p->c1 : p->c2; }
int recipes_parse(struct recipe *r, const char *t, int n, struct recipes_report *p)
{ (void)r; (void)t; (void)n; (void)p; return 0; }
int recipes_author_id(const char *a) { (void)a; return 0; }
int recipes_film_code(const struct recipe *r) { (void)r; return -1; }
int recipes_filename(const char *n, int s, char out[13]) { (void)n; (void)s; out[0] = 0; return 0; }
int recipes_slot(int index) { return index >= 0 && index < 3 ? index + 1 : 0; }
int recipes_slot_file(int slot) { return slot >= 1 && slot <= 3 ? slot - 1 : -1; }
int recipes_stock_default(int slot) { (void)slot; return 1; }
int recipes_capture(struct recipe *r, const char *n, struct recipes_report *p) { (void)r; (void)n; (void)p; return 0; }
int recipes_capture_stock(struct recipe *r, const char *n, int s) { (void)r; (void)n; (void)s; return 0; }
int recipes_write_stock(const struct recipe *r, int s) { (void)r; (void)s; return 0; }
int recipes_format(const struct recipe *r, char *o, int c) { (void)r; (void)o; (void)c; return 0; }
int recipes_format_copy(const struct recipe *r, const char *s, const char *f, char *o, int c)
{ (void)r; (void)s; (void)f; (void)o; (void)c; return 0; }
int recipes_format_file(const struct recipe *r, const char *s, char *o, int c)
{ (void)r; (void)s; (void)o; (void)c; return 0; }
int recipes_rename_file(const char *s, const char *n, char *o, int c) { return snprintf(o, (size_t)c, "%s>%s", s, n); }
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
void recipes_leave_poll(void) {}
int recipes_menu_pending(void) { return 0; }
void recipes_menu_poll(void) {}
void recipes_menu_refresh(void) {}
void recipes_preview_poll(void) {}
int recipes_preview_waiting(void) { return 0; }
void recipes_repair_preview_effect(void) {}
int x70_menu_post(void (*work)(void)) { (void)work; return 0; }
/* The pump's stock gates: nothing of stock's is busy here. */
int FM_Cardio_stockBusy(void) { return 0; }
int FM_CardioPace_poweringOff(void) { return powering_off; }
int FM_CardioPace_menuOpen(void) { return 0; }
int FM_CardioPace_sendKey(unsigned int code) { (void)code; return 0; }
int FM_Input_keyFilterRegisterFeature(FM_InputKeyFilterFn filter, unsigned int feature) { (void)filter; (void)feature; return 0; }
void x70_callback_issued(void) {}
void x70_callback_returned(void) {}
int x70_lifetime_stopping(void) { return 0; }
int x70_lifetime_drain_register(struct x70_lifetime_drain *d) { (void)d; return 0; }
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample s = {0};
    s.valid = required;
    s.values.recIdle = host_mode == 3;
    return s;
}

/* ---- Time ---------------------------------------------------------------- */
static unsigned int timer_seen, timer_due;
static void card_changed_event(void) { FM_Work_schedule(&recipes_work); }
/* Runs the next thing that happens; 0 when nothing ever will. */
static int step_time(void)
{
    unsigned int at;
    if (timer_seen != fake_timer_starts) { timer_seen = fake_timer_starts; timer_due = fake_now + fake_last_ms; }
    if (!fake_armed && !issued && !refresh_due) return 0;
    at = fake_armed ? timer_due : ~0u;
    if (issued && job_due <= at) at = job_due;
    if (refresh_due && refresh_due <= at) at = refresh_due;
    if (issued || refresh_due) busy_ms += at - fake_now;
    fake_now = at;
    if (issued && job_due == at) {
        struct FM_CardJobCompleted event = {issued, FM_CARDIO_DONE, 0, issued->generation};
        issued->state = FM_CARDIO_DONE; issued = 0; FM_cardioActive = 0; free_since = fake_now;
        card_job_completed(&event); host_pace_job_completed(&event);
    } else if (refresh_due && refresh_due == at) {
        struct FM_CardioJob other = {0};
        struct FM_CardJobCompleted event = {&other, FM_CARDIO_DONE, 0, 1};
        struct FM_SettingsChanged changed = {&recipes_settings};
        recipes_slots.stock_imported = 1;       /* this SD card already has the camera's C1..C7 */
        refresh_due = 0; refresh_done = 1; free_since = fake_now;
        settings_changed(&changed); card_job_completed(&event); host_pace_job_completed(&event);
    } else fake_fire();
    return 1;
}
static void power_on(void)
{
    FM_Work_setWiring(&wiring);
    FM_Work_prepare();
    FM_Work_phaseArrived(FM_PHASE_OVERLAYS);
    host_pace_start();
    free_since = fake_now;
    recipes_boot();
}
static void run_until_started(unsigned int jobs)
{ while (started < jobs) if (!step_time()) { printf("the load stopped after %u jobs\n", started); exit(1); } }
static void expect(int ok, const char *what)
{ if (!ok) { printf("FAIL %s (jobs %u, longest wait %u ms, count %d)\n", what, started, longest_wait, recipes_status.count); exit(1); } }
static void run_to_ready(void)
{
    int limit = 100000;
    while (!recipes_status.ready && --limit) if (!step_time()) break;
    expect(recipes_status.ready && !recipes_status.busy, "the load finishes");
    expect(recipes_status.count == FILES && recipes_files[FILES - 1].name[0], "every recipe is listed and named");
}

int main(int argc, char **argv)
{
    const char *scenario = argc > 1 ? argv[1] : "";
    unsigned int began = fake_now;
    power_on();
    if (!strcmp(scenario, "no-timed-waits")) {
        run_to_ready();
        printf("%d recipes ready after %u ms: SD card %u ms, longest wait with the SD card free %u ms\n",
               FILES, fake_now - began, busy_ms, longest_wait);
        /* Two listings, SETTINGS.JSN and one read per file. */
        expect(started == FILES + 3, "one job per listing and file");
        expect(longest_wait <= 3 * STEP_MS, "the next SD card job follows the last without a timed wait");
    } else if (!strcmp(scenario, "shot")) {
        unsigned int jobs, left;
        run_until_started(20);
        host_mode = 5;                          /* request_starts() refuses until REC is back */
        jobs = started;
        left = fake_now;
        while (fake_now - left < 2000 && step_time());
        expect(started == jobs, "no request while the camera is out of idle REC");
        if (fake_now - left < 2000) fake_advance(2000 - (fake_now - left));
        host_mode = 3;
        free_since = fake_now; longest_wait = 0;
        FM_Work_schedule(&recipes_work);        /* FM_CameraStateChanged */
        host_pace_job_completed(&(struct FM_CardJobCompleted){0});
        run_to_ready();
    } else if (!strcmp(scenario, "removed")) {
        run_until_started(20);
        card_in = 0;
        card_changed_event();
        while (step_time()) expect(fake_now - began < 60000, "the load ends");
        expect(!recipes_status.busy && !recipes_status.count, "nothing stays loaded");
    } else if (!strcmp(scenario, "asleep")) {
        /* A sleep closes storage; the same SD card is back at the wake. */
        unsigned int jobs;
        run_to_ready();
        jobs = started;
        for (asleep = 1; asleep >= 0; --asleep) {
            card_changed_event();
            began = fake_now;
            while (fake_now - began < 5000 && step_time());
            expect(recipes_status.ready && recipes_status.count == FILES && recipes_files[FILES - 1].name[0],
                   "the recipes stay loaded");
        }
        expect(started == jobs, "nothing is read again");
    } else if (!strcmp(scenario, "read-again")) {
        /* The same SD card, whose folders were not listed before the sleep. */
        const unsigned int seen_before = recipes_status.generation;
        unsigned int jobs;
        run_to_ready();
        jobs = started;
        watched_again(watched[0]);
        watched_again(watched[1]);
        while (step_time()) expect(fake_now - began < 120000, "the second load ends");
        expect(started == jobs + FILES + 3 && recipes_status.generation != seen_before, "both folders are read once more");
        expect(!recipes_status.busy && recipes_status.count == FILES && recipes_files[FILES - 1].name[0],
               "every recipe is listed and named again");
    } else if (!strcmp(scenario, "write-cut-off")) {
        run_to_ready();
        expect(recipes_rename(3, "NEW") == 0, "a rename is accepted");
        FM_Work_schedule(&recipes_work);
        while (!writes) expect(step_time(), "the rename writes");
        /* The camera sleeps inside the write, and the same SD card is back. */
        issued->state = FM_CARDIO_FAILED; issued->status = FM_CARDIO_INTERRUPTED;
        issued = 0; FM_cardioActive = 0; asleep = 1;
        began = fake_now;
        while (fake_now - began < 5000 && step_time());
        expect(writes == 1 && recipes_status.busy, "the rename waits for the SD card");
        asleep = 0; free_since = fake_now;
        card_changed_event();
        while (recipes_status.busy) expect(step_time(), "the rename ends");
        expect(writes == 2 && !strcmp(written[0], written[1]) && strstr(written[1], "R003.JSN=R003.JSN>NEW"),
               "all of it is written again");
        expect(recipes_status.result == 0 && !strcmp(recipes_files[3].name, "NEW"), "the rename is done");
    } else if (!strcmp(scenario, "hidden")) {
        int runs = 0;
        run_until_started(20);
        host_hidden = 1;
        while (step_time()) if (++runs > 20) expect(fake_now - began > 30000 || runs < 1000, "a hidden RECIPES schedules no work");
        expect(started == 20, "a hidden RECIPES reads nothing");
        host_hidden = 0;
        card_changed_event();                   /* FM_FeaturesChanged */
        run_to_ready();
    } else return 2;
    return 0;
}
