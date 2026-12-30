#include <assert.h>
#include <string.h>
#include "priority.h"
#include "x70_json.h"
#include "runtime.h"
struct priority_state d_range_priority;
static int post_result, posts, refreshes, settings_loaded;
static void (*queued)(void);
/* The restore work item; tick() runs it once if it is scheduled. */
extern const FM_Work restore_work;
static const FM_Work *scheduled;
int FM_Work_schedule(const FM_Work *work) { scheduled = work; return 1; }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms) { assert(ms == 300); scheduled = work; return 1; }
static void tick(void) { const FM_Work *work = scheduled; scheduled = 0; if (work) work->run(); }
int x70_settings_start(struct x70_settings_file *f, int ms)
{ assert(f == &d_range_priority_settings && ms == 300); return 0; }
int x70_settings_loaded(const struct x70_settings_file *f)
{ assert(f == &d_range_priority_settings); return settings_loaded; }
static unsigned int requests;
void FM_NativeSettingsRequestSave(struct x70_settings_file *f,struct FM_NativeSettingsTicket *ticket)
{ assert(f == &d_range_priority_settings && !ticket); ++requests; }
int FM_ToneRange_lastTone(void) { return 4; }
int FM_ToneRange_post(void (*callback)(void))
{ ++posts; if (!post_result) { assert(!queued); queued = callback; } return post_result; }
static int values[3] = {1, 3, 2}, allow_dr = 3, applications;
static int read_value(unsigned int id) { return values[id]; }
static void apply_value(unsigned int id, int key) { values[id] = key; ++applications; }
static int available(unsigned int id, int key) { assert(id == FM_TONE_RANGE_DYNAMIC_RANGE); return key <= allow_dr; }
static struct priority_stock stock = {read_value, apply_value, available, 4};
void d_range_priority_refresh(void)
{ ++refreshes; priority_enforce(&d_range_priority, &stock); }
void d_range_priority_restore(void) { d_range_priority_refresh(); }
void d_range_priority_select_loaded(int mode)
{ (void)priority_select(&d_range_priority, &stock, mode); priority_enforce(&d_range_priority, &stock); }
static void test_restore_retry(void)
{
    int i;
    assert(!d_range_priority_storage_start());
    tick();
    assert(!d_range_priority_ready && !scheduled);
    settings_loaded = 1;
    d_range_priority.mode = PRIORITY_STRONG;
    values[0] = 1; values[1] = 0; values[2] = 0;
    d_range_priority_settings.applied(0);
    assert(d_range_priority_ready && !scheduled);
    tick();
    assert(posts == 0 && !d_range_priority_restore_pending);
    post_result = -16;
    d_range_priority_settings.applied(1);
    assert(d_range_priority_restore_pending == 1 && d_range_priority_restore_status == -16);
    for (i = 0; i < 20; ++i) tick();
    assert(posts == 21 && refreshes == 0 && values[0] == 1);
    post_result = -5;
    tick();
    assert(d_range_priority_restore_pending == 1 && d_range_priority_restore_status == -5);
    post_result = 0;
    tick();
    assert(d_range_priority_restore_pending == 2 && queued && refreshes == 0);
    assert(!scheduled); /* a queued post retries nothing */
    for (i = 0; i < 20; ++i) tick();
    assert(posts == 23); /* no duplicate posts while UI has not executed */
    queued(); queued = 0;
    assert(refreshes == 1 && !d_range_priority_restore_pending && !d_range_priority_restore_status);
    assert(values[0] == 3 && values[1] == 4 && values[2] == 4);
    tick();
    assert(posts == 23 && !scheduled);
    d_range_priority.mode = PRIORITY_OFF;
    values[0] = 1; values[1] = 3; values[2] = 2;
}
static int decode_text(const char *text)
{ return d_range_priority_settings.decode(text, (int)strlen(text)); }
static void run_queued(void)
{ assert(queued); { void (*callback)(void) = queued; queued = 0; callback(); } }
static int encoded_mode(void)
{
    char text[256];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    assert(!d_range_priority_settings.encode(&writer) && x70_json_finish(&writer) > 0);
    return strstr(text, "\"mode\":0") ? 0 : strstr(text, "\"mode\":1") ? 1 :
           strstr(text, "\"mode\":2") ? 2 : 3;
}
/* lib/settings reloads after a card change (decode, then applied). The
 * first card's values must never reach the second card. */
static void test_card_swap(void)
{
    values[0] = 1; values[1] = 3; values[2] = 2; allow_dr = 3; post_result = 0;
    assert(priority_select(&d_range_priority, &stock, PRIORITY_STRONG));
    assert(values[0] == 3 && values[1] == 4 && values[2] == 4);
    /* A card without the section is OFF and restores the user's values. */
    assert(decode_text("{}") == 1 && d_range_priority_target == PRIORITY_OFF);
    assert(encoded_mode() == PRIORITY_OFF);
    d_range_priority_settings.applied(1);
    run_queued();
    assert(d_range_priority.mode == PRIORITY_OFF && d_range_priority_target == -1);
    assert(values[0] == 1 && values[1] == 3 && values[2] == 2);
    /* Another card's active mode snapshots the camera's current values,
     * not that card's stale snapshot. */
    values[0] = 2; values[1] = 1; values[2] = 1;
    assert(decode_text("{\"mode\":1,\"saved_dr\":0,\"saved_highlight\":0,\"saved_shadow\":0}") == 1);
    d_range_priority_settings.applied(1);
    run_queued();
    assert(d_range_priority.mode == PRIORITY_AUTO && d_range_priority.saved[0] == 2 &&
           d_range_priority.saved[1] == 1 && d_range_priority.saved[2] == 1);
    /* The same mode again needs no application. */
    assert(decode_text("{\"mode\":1,\"saved_dr\":0,\"saved_highlight\":0,\"saved_shadow\":0}") == 0);
    /* A replacement SD card's OFF does not queue a previous choice. */
    assert(decode_text("{}") == 1);
    assert(!requests);
    d_range_priority_settings.applied(1);
    run_queued();
    assert(d_range_priority.mode == PRIORITY_OFF && values[0] == 2 && values[1] == 1);
}
static void load(const char *text, int success)
{
    struct priority_state before = d_range_priority;
    assert((d_range_priority_settings.decode(text, (int)strlen(text)) > 0) == success);
    if (!success) assert(!memcmp(&before, &d_range_priority, sizeof before));
}
int main(void)
{
    struct priority_state s = {0, {0}};
    char text[256];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    test_restore_retry();
    assert(!priority_select(&s, &stock, -1));
    assert(!priority_select(&s, &stock, 4));
    allow_dr = 1;
    assert(!priority_select(&s, &stock, PRIORITY_WEAK));
    assert(!priority_select(&s, &stock, PRIORITY_STRONG));
    assert(priority_select(&s, &stock, PRIORITY_AUTO));
    assert(s.saved[0] == 1 && s.saved[1] == 3 && s.saved[2] == 2);
    assert(values[0] == 0 && values[1] == 4 && values[2] == 4);
    allow_dr = 2;
    assert(priority_select(&s, &stock, PRIORITY_WEAK));
    assert(values[0] == 2 && !priority_allowed(&stock, PRIORITY_STRONG));
    allow_dr = 3;
    assert(priority_select(&s, &stock, PRIORITY_STRONG));
    assert(values[0] == 3 && s.saved[0] == 1);
    applications = 0;
    priority_enforce(&s, &stock);
    assert(!applications); /* observer can reenter without repeated writes */
    values[0] = 1; allow_dr = 1;
    priority_enforce(&s, &stock);
    assert(values[0] == 1); /* never force unavailable DR */
    allow_dr = 3;
    priority_enforce(&s, &stock);
    assert(values[0] == 3);
    d_range_priority = s;
    assert(!d_range_priority_settings.encode(&writer));
    assert(x70_json_finish(&writer) > 0);
    memset(&d_range_priority, 0, sizeof d_range_priority);
    load(text, 1); /* cold-boot round trip includes the original user snapshot */
    assert(d_range_priority.mode == 3 && d_range_priority.saved[1] == 3);
    assert(priority_select(&d_range_priority, &stock, PRIORITY_OFF));
    assert(values[0] == 1 && values[1] == 3 && values[2] == 2);
    load("{\"mode\":1}", 0);
    load("{\"mode\":4,\"saved_dr\":1,\"saved_highlight\":2,\"saved_shadow\":2}", 0);
    load("{\"mode\":1,\"saved_dr\":4,\"saved_highlight\":2,\"saved_shadow\":2}", 0);
    load("{\"mode\":1,\"saved_dr\":1,\"saved_highlight\":-1,\"saved_shadow\":2}", 0);
    load("{\"mode\":1,\"saved_dr\":1,\"saved_highlight\":2,\"saved_shadow\":2,\"extra\":0}", 0);
    test_card_swap();
    return 0;
}
