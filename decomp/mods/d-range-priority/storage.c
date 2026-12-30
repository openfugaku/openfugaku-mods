#include "fm_work.h"
#include "fm_json.h"
#include "x70_json.h"
#include "fm_event.h"
#include "runtime.h"

static char buffer[512];
/* A mode read from another card after a swap, applied on the UI task from
 * the camera's current state (priority_select), or -1. */
volatile int d_range_priority_target = -1;
static int decoded;
/* Numeric stock menu keys, never raw backup bytes. A present section needs
 * all four properties, so an active mode can never load without its
 * original snapshot. A missing or empty section is OFF. */
static const char *const fields[] = {"mode", "saved_dr", "saved_highlight", "saved_shadow"};
static int decode(const char *text, int length)
{
    struct x70_json json;
    jsmntok_t tokens[16];
    int values[4] = {PRIORITY_OFF, 0, 0, 0}, i, token, empty;
    if (x70_json_parse(&json, text, length, tokens, 16) < 0 ||
        tokens[0].type != JSMN_OBJECT) return -22;
    empty = tokens[0].size == 0;
    if (!empty && tokens[0].size != 4) return -22;
    for (i = 0; !empty && i < 4; ++i) {
        token = x70_json_find(&json, 0, fields[i]);
        if (token < 0 || x70_json_integer(&json, token, &values[i]) < 0 ||
            values[i] < 0 || values[i] > (i < 2 ? 3 : FM_ToneRange_lastTone())) return -22;
    }
    if (decoded) {
        /* This card's mode, from the camera's current values: leaving an
         * active mode restores the user's snapshot; entering one takes it. */
        if (values[0] == d_range_priority.mode && d_range_priority_target < 0) return 0;
        d_range_priority_target = values[0];
        return 1;
    }
    decoded = 1;
    if (!empty) for (i = 0; i < 3; ++i) d_range_priority.saved[i] = values[i + 1];
    __sync_synchronize();
    d_range_priority.mode = values[0];
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    int i;
    x70_json_text(writer, "{");
    for (i = 0; i < 4; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_quote(writer, fields[i], 32);
        x70_json_text(writer, ":");
        x70_json_int(writer, i ? d_range_priority.saved[i - 1] :
                     d_range_priority_target >= 0 ? d_range_priority_target : d_range_priority.mode);
    }
    x70_json_text(writer, "}");
    return writer->error ? -22 : 0;
}
/* 0 applied/unused, 1 needs a post, 2 queued or executing on UI. Only
 * the UI callback clears pending; a successful enqueue is not completion. */
volatile unsigned int d_range_priority_restore_pending;
int d_range_priority_restore_status;
/* Passive walkthrough observation; the load gate also requires REC idle. */
unsigned int d_range_priority_ready;
static void retry_restore(void);
/* Runs when a load wants a restore, then every 300 ms only while a menu
 * post keeps failing. */
FM_WORK_DEFINE(restore_work, retry_restore, FM_PHASE_MAIN);
static void restore_on_ui(void)
{
    int target = d_range_priority_target;
    if (target >= 0) {
        d_range_priority_target = -1;
        d_range_priority_select_loaded(target);
    } else d_range_priority_restore();
    d_range_priority_restore_status = 0;
    __sync_lock_release(&d_range_priority_restore_pending);
}
static void retry_restore(void)
{
    int status;
    d_range_priority_ready = x70_settings_loaded(&d_range_priority_settings);
    if (!__sync_bool_compare_and_swap(&d_range_priority_restore_pending, 1, 2)) return;
    status = FM_ToneRange_post(restore_on_ui);
    if (status) {
        d_range_priority_restore_status = status;
        __sync_lock_test_and_set(&d_range_priority_restore_pending, 1);
        (void)FM_Work_scheduleAfter(&restore_work, 300);
    }
}
int d_range_priority_storage_start(void)
{
    return x70_settings_start(&d_range_priority_settings, 300);
}
/* Card completion runs on the settings run; stock setters run on UI. */
static void loaded(int used)
{
    if (used) {
        __sync_lock_test_and_set(&d_range_priority_restore_pending, 1);
        retry_restore();
    }
    /* The applied callback runs before the document reaches READY, so the
     * load status is not observable yet; a successful apply is readiness. */
    d_range_priority_ready = 1;
}
FM_NATIVE_SETTINGS_SHARED struct x70_settings_file d_range_priority_settings =
    X70_SETTINGS_SECTION("d_range_priority", decode, encode, buffer, sizeof buffer, loaded);
