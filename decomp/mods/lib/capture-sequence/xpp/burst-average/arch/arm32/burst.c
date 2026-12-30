/* One press, one burst, one picture.
 *
 * Stock's continuous drive takes the frames while the shutter button counts as
 * held; this file holds it until the window ends. Each finished frame goes into
 * the averaging tree before stock encodes it, and its record is cancelled with
 * stock's own per-record flag, so it writes no file and gives its memory back.
 * The last frame carries the average into stock's encoder and is saved. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_work.h"
#include "fm_camera_state.h"
#include "fm_input.h"
#include "x70_menu.h"
#include "fm_still_run_events.h"
#include "fm_burst_window.h"
#include "../../../../include/fm_burst_average.h"
#include "burst.h"
#include <string.h>

enum {
    RAW_BUFFERS = 26,               /* stock's pool of still raw frames */
    FIRST = 0, WORK, TREE,           /* the first frame, alignment memory, the tree */
    BUFFERS = TREE + X70_AVERAGE_MAX_BUFFERS,
    KEY_S1 = XPP_KEY_S1, KEY_S2 = XPP_KEY_S2,
    KEY_RELEASED = 0x800,
    PERIOD_MS = 200,                /* XPP_RECORD_BURST_RATE_5 */
    FIRST_PERIOD_MS = 300,          /* stock's first period is up to half as long again */
    SETTLE_MS = 2 * PERIOD_MS,      /* the released burst opens no further frame */
    IN_FLIGHT = 16,                 /* frames opened and not yet encoded: far more than stock has buffers */
};
struct still_buffer { short id; unsigned char pool, reserved; const unsigned int *entry; };
#define BUFFER_ADDRESS(buffer) ((buffer).entry[1])

extern int still_buffer_alloc(unsigned int pool, unsigned int first, unsigned int order,
                              struct still_buffer *buffer, unsigned int flag);
extern void still_buffer_free(struct still_buffer *buffer);
extern unsigned int dispatch_elapsed_milliseconds(unsigned int since);
static unsigned int now_ms(void) { return dispatch_elapsed_milliseconds(0); }
extern volatile unsigned char info_self_timer_count;
extern void *volatile osd_record_state;
extern volatile unsigned char input_record_mode[];
extern unsigned int remaining_shots_index(unsigned int raw, unsigned int size, unsigned int quality,
                                          unsigned int aspect);
extern unsigned int remaining_shots(void *state, unsigned int index);
extern void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags);

/* ARMED: pressed; stock has not opened a frame, nothing is taken yet.
 * OPENING: the first frame's record is opened and the memory is being taken. */
enum phase { IDLE, ARMED, OPEN, CLOSING, FAILED, OPENING };

/* What tests and the debugger read about the last sequence. */
X70_SHARED struct FM_BurstAverageReport {
    volatile unsigned int phase, started, merged, moved, rejected, discarded, saved;
    volatile unsigned int window_ms, exposure_ms, first_ms, last_ms;
    volatile int error;
} FM_BurstAverage_report;
#define report FM_BurstAverage_report

static const struct FM_BurstAverage *feature;
static struct FM_BurstWindow window;
static unsigned int starts[IN_FLIGHT];
static volatile int planned;        /* the plan stands: focus and exposure are fixed */
static struct x70_image_average tree;
static struct still_buffer buffers[BUFFERS];
static volatile unsigned int buffer_count;
static unsigned int capacity;
static unsigned int room;                   /* frames the card's count lets stock take */
static volatile unsigned int held_keys;     /* releases kept from stock: 1 S1, 2 S2 */
static volatile unsigned int encoded;       /* records that reached the encoder */
static volatile int frame_ready;            /* the newest frame is in the tree */
static volatile int finished;               /* the average is in stock's frame */

/* Stock may still be developing earlier photos when the button is pressed. Records are numbered from 1 in
 * the order they are opened, and stock observes and encodes each in that order. A burst owns the records from
 * its first one on; every other is left to stock, untouched and uncounted. */
extern unsigned int record_slot_opened(unsigned int back);  /* 0: the record opened last */
extern unsigned char *record_of_slot(unsigned int slot);
static unsigned char *records[IN_FLIGHT];           /* by number */
static volatile unsigned int records_opened, records_encoded, first_own;    /* first_own: 0 before a burst's first */

/* The number of a record opened lately, or 0. */
static unsigned int number_of(const unsigned char *record)
{
    unsigned int number = records_opened, oldest = number > IN_FLIGHT ? number - IN_FLIGHT : 0;
    for (; record && number > oldest; --number)
        if (records[number % IN_FLIGHT] == record) return number;
    return 0;
}

static void free_buffers(void)
{
    while (buffer_count) still_buffer_free(&buffers[--buffer_count]);
}

static int take_buffers(unsigned int count)
{
    while (buffer_count < count) {
        struct still_buffer *b = &buffers[buffer_count];
        memset(b, 0, sizeof *b);
        if (!still_buffer_alloc(RAW_BUFFERS, 0, 2, b, 1) || !b->entry) { free_buffers(); return -12; }
        ++buffer_count;
    }
    return 0;
}

/* UI task: let go of the shutter button for stock. */
static void release_keys(void)
{
    unsigned int keys = __sync_lock_test_and_set(&held_keys, 0);
    if (keys & 2) ui_queue_priority_event(KEY_S2, 0, KEY_RELEASED);
    if (keys & 1) ui_queue_priority_event(KEY_S1, 0, KEY_RELEASED);
}

static int busy(void) { return report.phase != IDLE; }
int FM_BurstAverage_isPlanned(void) { return busy() && planned; }
int FM_BurstAverage_wanted(void) { return feature && feature->wanted(); }
void FM_BurstAverage_use(const struct FM_BurstAverage *user) { feature = user; }

/* A frame joins when at least half of its exposure lies inside the window. It
 * always starts a little after the one before it has ended, so whole exposures
 * alone would leave a window of two exposures with a single frame. */
static struct FM_BurstTiming timing_of(const struct FM_BurstPlan *plan)
{
    return (struct FM_BurstTiming){plan->window_ms, plan->exposure_ms, plan->exposure_ms / 2, PERIOD_MS, FIRST_PERIOD_MS};
}

int FM_BurstAverage_canTake(const struct FM_BurstPlan *plan)
{
    struct FM_BurstTiming timing = timing_of(plan);
    return FM_BurstWindow_fitsTwo(&timing);
}

static void close_window(void)
{
    if (__sync_bool_compare_and_swap(&report.phase, OPEN, CLOSING))
        (void)x70_menu_post(release_keys);
}

static void watch(void);
FM_WORK_DEFINE(watch_work, watch, FM_PHASE_OVERLAYS);

/* UI task: every frame has left the encoder, so nothing uses the memory. Stock's
 * free waits for a semaphore, which watch() must not do on the timer. */
static void end(void)
{
    if ((report.phase != CLOSING && report.phase != FAILED) ||
        encoded != report.started) {
        (void)FM_Work_scheduleAfter(&watch_work, 20);
        return;
    }
    free_buffers();
    report.phase = IDLE;
}

static void fail(int error)
{
    report.error = error;
    report.phase = FAILED;
    (void)x70_menu_post(release_keys);
}

/* The end of a sequence, also of one that stock stopped or refused. */
static void watch(void)
{
    unsigned int now = now_ms(), quiet = now - report.last_ms;
    switch (report.phase) {
    case IDLE: return;
    case ARMED:
        /* The self-timer counts down here. Without it, a missing, locked or full
         * card makes stock answer the press with its own message. */
        if (!held_keys || info_self_timer_count) report.last_ms = now;
        else if (quiet > FM_BURST_START_LIMIT_MS && __sync_bool_compare_and_swap(&report.phase, ARMED, IDLE)) {
            (void)x70_menu_post(release_keys);
            return;
        }
        break;
    case OPENING: break;
    case OPEN:
        /* The next frame closes the window (frame_open); stock ended the burst without one. */
        if (encoded == report.started && quiet > report.exposure_ms + FM_BURST_NEXT_LIMIT_MS) fail(-110);
        break;
    default:
        if (encoded == report.started && (finished || report.phase == FAILED) &&
            quiet > SETTLE_MS && !x70_menu_post(end)) return;
        /* Stock owes a frame it will not bring: the memory is not in use. */
        if (quiet > report.window_ms + FM_BURST_DRAIN_LIMIT_MS) {
            if (!report.error) report.error = -110;
            encoded = report.started;
            report.phase = FAILED;
        }
        break;
    }
    (void)FM_Work_scheduleAfter(&watch_work, 20);
}

/* UI task, the user's full press. 0 when the feature has no plan for it. */
static int begin(void)
{
    struct FM_BurstPlan plan;
    planned = 0;
    if (feature->plan(&plan)) {
        feature->refused();
        return 0;
    }
    memset(&report, 0, sizeof report);
    report.last_ms = now_ms();
    encoded = 0;
    frame_ready = finished = 0;
    first_own = 0;
    report.phase = ARMED;
    (void)FM_Work_scheduleAfter(&watch_work, 20);
    return 1;
}

/* Record task, before the first frame's record. Focus and exposure are fixed. */
static void open_window(void)
{
    struct FM_BurstPlan plan;
    int error = feature->plan(&plan);
    unsigned int levels = 1, period;
    if (error) { fail(error); return; }
    planned = 1;
    /* Stock ends a burst by itself when the count of remaining shots runs out,
     * and it counts the discarded frames too. */
    room = remaining_shots(osd_record_state, remaining_shots_index(0,
        input_record_mode[XPP_RECORD_SETTINGS_SIZE], XPP_RECORD_QUALITY_FINE,
        input_record_mode[XPP_RECORD_SETTINGS_ASPECT]));
    if (!room) room = 1;
    report.window_ms = plan.window_ms;
    report.exposure_ms = plan.exposure_ms;
    window.timing = timing_of(&plan);
    period = plan.exposure_ms > PERIOD_MS ? plan.exposure_ms : PERIOD_MS;
    capacity = report.window_ms / period + 2;
    if (capacity > X70_AVERAGE_CAPACITY_MAX_FRAMES) capacity = X70_AVERAGE_CAPACITY_MAX_FRAMES;
    while (1u << levels <= capacity) ++levels;
    memset(&tree, 0, sizeof tree);
    /* One plane more than the tree needs: a moved frame is rendered there. */
    error = take_buffers(TREE + levels + 1);
    if (error) fail(error);
    else (void)__sync_bool_compare_and_swap(&report.phase, OPENING, OPEN);  /* else given up meanwhile */
}

/* BACK gives the sequence up, and so does PLAY: the memory is stock's in
 * playback. Stock must not leave the screen for it. Before the
 * first frame it is stock's own key, which also stops the self-timer. */
static int leaving;                 /* that key is held: its release is ours too */
static int back(unsigned int phase)
{
    int swallow = leaving;
    if (phase == FM_INPUT_KEY_PRESS) {
        if (__sync_bool_compare_and_swap(&report.phase, ARMED, IDLE)) release_keys();
        leaving = swallow = busy();
        if (leaving && report.phase != FAILED && !finished) fail(-125);
    } else if (phase == FM_INPUT_KEY_RELEASE) {
        leaving = 0;
    }
    return swallow;
}

static int key_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int key = code == KEY_S2 ? 2 : code == KEY_S1 ? 1 : 0;
    (void)operation;
    if (code == XPP_KEY_DISP_B || (code == XPP_KEY_K_PLAY && report.phase != ARMED && (busy() || leaving)))
        return back(phase);
    if (!key) return 0;
    if (phase == FM_INPUT_KEY_PRESS) {
        if (busy()) return 1;
        return key == 2 && FM_BurstAverage_wanted() && FM_CameraState_mode() == FM_CAMERA_STATE_REC && !begin();
    }
    if (phase == FM_INPUT_KEY_RELEASE &&
        (report.phase == ARMED || report.phase == OPENING || report.phase == OPEN)) {
        __sync_fetch_and_or(&held_keys, key);
        return 1;
    }
    return 0;
}
static void install(void) { (void)FM_Input_keyFilterRegister(key_filter); }
FM_ON(FM_BootSettings, install);

/* Record task: stock opens the record of the next frame. The window is closed
 * here and only here, so there is always a frame left to carry the average. */
extern void record_frame_open(unsigned int a, unsigned int b, unsigned int c, unsigned int d);
static void frame_open(unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    unsigned int now, opening = __sync_bool_compare_and_swap(&report.phase, ARMED, OPENING);
    if (busy()) {
        now = now_ms();
        /* Pressed without a pause, stock opens the first record and only then focuses and meters:
         * the second frame settles where the window starts. */
        if (opening) FM_BurstWindow_begin(&window, &(const struct FM_BurstTiming){0, 0, 0, 0, 0}, starts, IN_FLIGHT);
        FM_BurstWindow_open(&window, now);
        report.first_ms = window.first;
        report.last_ms = now;
        if (opening) first_own = records_opened + 1;
        report.started = window.opened;     /* before the memory is taken: the end waits for this frame */
        if (opening) open_window();
        /* The next frame starts after this exposure at the earliest. */
        if (report.phase == OPEN && (report.started >= room || FM_BurstWindow_isLast(&window, now))) close_window();
    }
    records[(records_opened + 1) % IN_FLIGHT] = 0;
    ++records_opened;
    FM_STOCK(record_frame_open)(a, b, c, d);
    records[records_opened % IN_FLIGHT] = record_of_slot(record_slot_opened(0));
}
FM_HOOK_ENTRY(record_frame_open, frame_open);

static struct x70_image_plane plane_at(unsigned int address, const struct FM_StillReached *p)
{
    struct x70_image_plane v = {address, p->stride * p->height, p->stride, p->width * 2, p->height, 0};
    return v;
}

static int join_first(const struct x70_image_plane *source, const struct FM_StillReached *still)
{
    struct x70_image_plane planes[X70_AVERAGE_MAX_BUFFERS], first;
    unsigned int i, count = buffer_count - TREE;
    int error;
    for (i = 0; i < count; ++i) planes[i] = plane_at(BUFFER_ADDRESS(buffers[TREE + i]), still);
    first = plane_at(BUFFER_ADDRESS(buffers[FIRST]), still);
    error = FM_BurstAverage_transfer(0, source, source, &first, 256, 0, 1);
    if (!error) error = FM_BurstAverage_placeReference(&first, (unsigned char *)BUFFER_ADDRESS(buffers[WORK]));
    return error ? error : x70_image_average_begin_weighted_capacity(&tree, planes, count, &first,
        capacity < 2 ? 2 : capacity, FM_BurstAverage_transfer, 0);
}

/* 1 when the frame is in the average, 0 when it does not match the first. */
static int join(const struct x70_image_plane *source)
{
    unsigned int slot;
    int error = x70_image_average_borrow(&tree, 1, &slot), place;
    if (error) return error;
    place = FM_BurstAverage_place(source, x70_image_average_buffer(&tree, slot));
    if (place == MOVED) {
        ++report.moved;
        error = x70_image_average_append_prepared(&tree, slot);
        return error ? error : 1;
    }
    error = x70_image_average_release(&tree, 1u << slot);
    if (place < 0 || error) return place < 0 ? place : error;
    if (place == NO_MATCH) {
        ++report.rejected;
        return 0;
    }
    error = x70_image_average_append(&tree, source);
    return error ? error : 1;
}

/* Record task, a finished frame before its JPEG. */
static void observe(const struct FM_StillReached *still)
{
    struct x70_image_plane source;
    int error, joined;
    /* Observed just before its record is encoded: with an earlier record still to come, this is that one. */
    if (report.phase == IDLE || !first_own || records_encoded + 1 < first_own) return;
    FM_XppStill_dropFrame();
    if (report.phase == FAILED || finished) return;
    if (!still->pixels) return;
    source = plane_at((unsigned int)still->pixels, still);
    frame_ready = 0;
    if (!report.merged) {
        error = join_first(&source, still);
        joined = !error;
    } else if (FM_BurstWindow_holds(&window, encoded) > 0 && report.merged < capacity) {
        error = join(&source);
        joined = error > 0;
    } else {                                /* started too late to belong */
        error = joined = 0;
    }
    if (error < 0) { fail(error); return; }
    report.merged += (unsigned int)joined;
    frame_ready = joined;
    /* Nothing further is on its way: this frame carries the average. */
    if (encoded + 1 == report.started && report.phase == CLOSING) {
        if (report.merged > 1 || !frame_ready) {
            struct x70_image_plane first = plane_at(BUFFER_ADDRESS(buffers[FIRST]), still);
            error = report.merged > 1 ? x70_image_average_finalize(&tree, &source) :
                FM_BurstAverage_transfer(0, &first, &first, &source, 256, 0, 1);
            if (error) { fail(error); return; }
        }
        finished = 1;
        FM_XppStill_keepFrame();
    }
}
FM_ON(FM_StillReached, observe);

/* Record task, the encoder's turn: only the average is written. */
static volatile unsigned char *own_cancel;
int FM_BurstAverage_encode(unsigned int *args)
{
    unsigned char *record = *(unsigned char **)args[0];
    unsigned int number = number_of(record);
    if (number) records_encoded = number;
    if (report.phase == IDLE || !first_own || number < first_own) return 0;
    ++encoded;
    report.last_ms = now_ms();
    if (finished && !report.saved) {
        report.saved = 1;
        return 0;
    }
    own_cancel = record + XPP_RECORD_CANCEL_OFFSET;
    *own_cancel = 1;
    ++report.discarded;
    return 0;
}
FM_HOOK_ENTRY_ARGS(rec_amp_stage, FM_BurstAverage_encode);

/* In a burst stock copies a cancelled record's flag into the next record, which
 * ends the burst. The flag set above stays with its own frame: the copy then
 * reads a clear one. */
static unsigned char *inherit_from(unsigned int slot)
{
    static unsigned char clear;
    unsigned char *record = record_of_slot(slot);
    return record + XPP_RECORD_CANCEL_OFFSET == own_cancel ? &clear - XPP_RECORD_CANCEL_OFFSET : record;
}
extern char record_cancel_inherit_site[];
FM_HOOK_BL_SITE(record_cancel_inherit_site, inherit_from);

void FM_BurstAverage_cancel(void)
{
    if (__sync_bool_compare_and_swap(&report.phase, ARMED, IDLE)) release_keys();
    else if (busy() && !finished) fail(-125);
}
static void state_changed(void)
{
    /* Not "other than shooting": the self-timer's countdown is a state of its own. */
    if (FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK) FM_BurstAverage_cancel();
}
FM_ON(FM_CameraStateChanged, state_changed);
