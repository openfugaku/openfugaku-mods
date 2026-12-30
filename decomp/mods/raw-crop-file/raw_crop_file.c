/* RAW CROP FILE on the X70 1.10 (x70-110): an XMP sidecar (DSCFnnnn.XMP,
 * xmp.c: the 544-byte round-4 packet Lightroom reads on import) beside every
 * cropped RAF, so Lightroom opens the RAW with the
 * digital teleconverter window and the aspect the JPEG has, or the aspect
 * alone when the digital teleconverter is off.
 *
 * Port of the X100F 2.12 port (xpp/raw_crop_file.c), which carries the full
 * design. The X70 differs in where the crop comes from and in its lib/cardio
 * (no checked write, no request-time gate):
 *
 * Recording side: record_process_capture_dimensions 0x0116a300 appends the
 * extension to the file name (the append of ".RAF" / ".JPG", 5 bytes). When
 * ".RAF" is appended, the shot's folder and number are queued with the crop
 * the raw-teleconverter mod writes into that RAF. Nothing is written there:
 * the RAF is still being written.
 *
 * Crop: lib/capture-crop owns the committed zoom/aspect selection and the
 * geometry used by RAF tags and both JPEG MakerNotes. The sidecar copies
 * that same composed rectangle into its queue. RAW CROP FILE controls only
 * this optional file; embedded metadata remains enabled.
 *
 * Timer side (stock software timer, armed only while the queue holds entries
 * or a request is in flight; 250 ms samples): once the camera is in idle live
 * view (FM_CameraState_recIdle(): REC, no capture or save transition) with no
 * stock card I/O (FM_Cardio_stockBusy) for two samples in a row, the RAF's
 * first 64 bytes are read (FM_Cardio_readAt: it exists and is a RAF, so a
 * sidecar never outlives a failed photo), then the sidecar is written with one
 * write and one sized close (FM_Cardio_write: stock mode 1 replaces an
 * orphan of the same number). Card removal (media epoch), refused writes, OFF,
 * a nearly full card, a failed request or ten minutes without a write drop
 * entries; the photo is never touched. A lost request (lib/cardio's watchdog)
 * is abandoned and no sidecar is written again until power-on. A full queue (a
 * long burst) drops the newest crops.
 */
#include "api.h"
#include "fm_capture_crop_target.h"
#include "fm_camera_state.h"
#include "path.h"
#include "raw_crop_xmp.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"
#include "x70mod.h"

#include "fm_picture_naming.h"

#define RAW_CROP_QUEUE 8u               /* power of two */
#define RAW_CROP_QUIET_SAMPLES 2u
#define RAW_CROP_SAMPLE_MS 250u
#define RAW_CROP_BUSY_MS 50u
#define RAW_CROP_GIVE_UP_MS 60000u      /* an entry waits a minute at most */
/* A job not ended by then is abandoned (lib/cardio's own watchdog is 40 s). */
#define RAW_CROP_JOB_MS 60000u
#define RAW_CROP_HEAD_BYTES 64u         /* one DMA line (lib/cardio's read rule) */
#define RAW_CROP_HEAD_TRIES 8u          /* retries of a failed or short head read */
#define RAW_CROP_FOLDER_BYTES 40u       /* FM_CardioJob.folder */

struct raw_crop_entry {
    char folder[RAW_CROP_FOLDER_BYTES]; /* DCIM\\100_FUJI */
    char name[13];                      /* "DSCF0453.XMP" */
    unsigned int epoch;
    struct FM_crop_rectangle crop;
};

/* Single producer (recording task), single consumer (timer). */
X70_SHARED static struct raw_crop_entry raw_crop_queue[RAW_CROP_QUEUE];
/* Not static: the walkthroughs read them. */
X70_SHARED volatile unsigned int raw_crop_head, raw_crop_tail;
X70_SHARED struct FM_CardioJob raw_crop_job;
/* lib/cardio's DMA rule: a write source starts on a 64-byte line; a read
 * destination covers whole lines. */
X70_SHARED static char raw_crop_text[RAW_CROP_XMP_BYTES] __attribute__((aligned(64)));
X70_SHARED_READ static char raw_crop_head_bytes[RAW_CROP_HEAD_BYTES] __attribute__((aligned(64)));
static char raw_crop_pattern[13];
enum { RAW_CROP_IDLE, RAW_CROP_LISTING, RAW_CROP_LISTED, RAW_CROP_WRITING };
X70_SHARED volatile int raw_crop_stage;
static unsigned int raw_crop_quiet;
/* Failed or short head reads of the entry at the tail, which wait a little:
 * the RAF can still be open when the camera reaches idle live view. */
static unsigned int raw_crop_heads;
static unsigned int raw_crop_since;     /* ms the head entry began waiting, once raw_crop_timed */
static int raw_crop_timed;
/* ms the request in flight was submitted, and of the last tick. */
X70_SHARED volatile unsigned int raw_crop_job_since, raw_crop_clock;
static int raw_crop_flush;              /* drop every entry once the request in flight ends */
/* A request was abandoned: nothing more is queued or written until power-on. */
X70_SHARED volatile unsigned int raw_crop_halted;
/* Why the queue was last dropped: 1 halted, 2 OFF, 4 writes refused, 8 another
 * card, 16 a minute without a write. */
X70_SHARED volatile unsigned int raw_crop_why;
/* Diagnostics: held = samples refused because the camera was not in idle live
 * view; path_rejected = names this body writes in a shape the parse refuses;
 * zoom = the still's teleconverter numerator of the last RAF (diagnostic
 * only); abandoned / lost = requests given up by this mod's backstop /
 * lib/cardio's watchdog (either halts). */
X70_SHARED volatile unsigned int raw_crop_queued, raw_crop_written, raw_crop_dropped,
    raw_crop_held, raw_crop_abandoned, raw_crop_ticks, raw_crop_not_raf, raw_crop_lost,
    raw_crop_path_rejected, raw_crop_zoom;

/* Metadata and optional sidecars use the same committed capture crop. */
static int raw_crop_shot_geometry(struct FM_crop_rectangle *crop)
{
    struct FM_capture_crop capture;
    FM_capture_crop_current(&capture);
    raw_crop_zoom = capture.zoom_numerator;
    return FM_capture_crop_bounds(&capture, FM_CAPTURE_CROP_WIDTH, FM_CAPTURE_CROP_HEIGHT, crop);
}

/* ---- the timer ---- */

static void raw_crop_tick(void);
X70_SHARED static struct x70_timer raw_crop_timer;
X70_SHARED static volatile int raw_crop_armed;
static void raw_crop_arm(unsigned int ms)
{
    raw_crop_timer.running = 0;         /* a one-shot that fired: nothing to cancel */
    if (x70_timer_start(&raw_crop_timer, X70_TIMER_ONESHOT, ms, raw_crop_tick) != 0) raw_crop_armed = 0;
}
/* Recording task: start the timer unless it is armed; the tick re-arms itself
 * while it has work. */
static void raw_crop_kick(void)
{
    if (raw_crop_timer.hold > 0 && __sync_bool_compare_and_swap(&raw_crop_armed, 0, 1)) raw_crop_arm(RAW_CROP_SAMPLE_MS);
}
/* The timer's registry entry is taken once on the ui task (late start), so the
 * recording task's first kick never touches lib/lifetime's registry. TEARDOWN
 * stops a pending one-shot. */
static int raw_crop_timer_stop(void *context)
{
    (void)x70_timer_stop(context);
    return 0;
}
static void raw_crop_start(void)
{
    int hold = x70_lifetime_hold(raw_crop_timer_stop, &raw_crop_timer);
    if (hold > 0) raw_crop_timer.hold = hold;
}
FM_ON(FM_BootScreenOn, raw_crop_start);

/* Recording task: "X:\\DCIM\\100_FUJI\\DSCF0453" was just named for a RAF. */
static void raw_crop_named(const char *path)
{
    struct raw_crop_entry *entry;
    unsigned int head = raw_crop_head;
    if (raw_crop_halted) return;
    if (head - raw_crop_tail >= RAW_CROP_QUEUE) { raw_crop_dropped++; return; }
    entry = &raw_crop_queue[head & (RAW_CROP_QUEUE - 1)];
    if (!raw_crop_split(path, entry->folder, RAW_CROP_FOLDER_BYTES, entry->name)) {
        raw_crop_path_rejected++;
        return;
    }
    if (!raw_crop_shot_geometry(&entry->crop)) return;
    entry->epoch = FM_Cardio_mediaEpoch();
    __sync_synchronize();
    raw_crop_head = head + 1;
    raw_crop_queued++;
    raw_crop_kick();
}

static void raw_crop_named_picture(const struct FM_PictureNamed *named)
{
    const char *source = named->extension;
    if (save_data_raw_crop_file && source[0] == '.' && source[1] == 'R' && source[2] == 'A' && source[3] == 'F')
        raw_crop_named(named->path);
}
FM_ON(FM_PictureNamed, raw_crop_named_picture);

/* The gate of every step: idle live view and no stock card I/O. */
static int raw_crop_quiet_now(void)
{
    return FM_CameraState_recIdle() && !FM_Cardio_stockBusy();
}

static void raw_crop_drop_all(void)
{
    raw_crop_dropped += raw_crop_head - raw_crop_tail;
    raw_crop_tail = raw_crop_head;
    raw_crop_stage = RAW_CROP_IDLE;
    raw_crop_quiet = raw_crop_timed = raw_crop_heads = 0;
    raw_crop_flush = 0;
}

static void raw_crop_next(int written)
{
    if (written) raw_crop_written++;
    else raw_crop_dropped++;
    raw_crop_stage = RAW_CROP_IDLE;
    raw_crop_quiet = raw_crop_timed = raw_crop_heads = 0;
    raw_crop_tail++;
}

/* One job at a time: LISTING reads the RAF's head (it exists and is a RAF),
 * WRITING makes the sidecar in one write and one sized close. Every end drops
 * the entry: a retry is a fresh sample of the same entry. */
static void raw_crop_finish(void)
{
    int done = raw_crop_job.state == FM_CARDIO_DONE;
    if (!done && raw_crop_job.status == FM_CARDIO_TIMED_OUT) {
        raw_crop_halted = 1;
        raw_crop_lost++;
        done = 0;
    }
    if (raw_crop_stage == RAW_CROP_LISTING) {
        if (done && raw_crop_job.length == (int)RAW_CROP_HEAD_BYTES &&
            raw_crop_head_bytes[0] == 'F' && raw_crop_head_bytes[1] == 'U' && raw_crop_head_bytes[8] == 'C' &&
            raw_crop_head_bytes[9] == 'C' && raw_crop_head_bytes[10] == 'D') {
            raw_crop_stage = RAW_CROP_LISTED;
            return;
        }
        /* A failed or short read may be a RAF still being written; the entry's
         * deadline bounds the retries. */
        if (raw_crop_heads < RAW_CROP_HEAD_TRIES) {
            raw_crop_heads++;
            raw_crop_stage = RAW_CROP_IDLE;
            raw_crop_quiet = 0;
            return;
        }
        if (done) raw_crop_not_raf++;
    }
    raw_crop_next(raw_crop_stage == RAW_CROP_WRITING && done);
}

/* Returns the next sample delay, or 0 when there is nothing left to do. */
static unsigned int raw_crop_step(void)
{
    struct raw_crop_entry *entry;
    unsigned int i, now = (unsigned int)dispatch_elapsed_milliseconds(0);
    int status, ready, busy;
    raw_crop_clock = now;
    raw_crop_ticks++;
    /* Sample first: lib/cardio's watchdog, its recorded callbacks and the
     * removal epoch only advance when presence and the queue are sampled. */
    ready = FM_Cardio_ready();
    busy = FM_Cardio_busy();
    if (raw_crop_stage == RAW_CROP_LISTING || raw_crop_stage == RAW_CROP_WRITING) {
        if (raw_crop_job.state == FM_CARDIO_BUSY) {
            entry = &raw_crop_queue[raw_crop_tail & (RAW_CROP_QUEUE - 1)];
            if (!save_data_raw_crop_file || entry->epoch != FM_Cardio_mediaEpoch())
                raw_crop_flush = 1;
            if (now - raw_crop_job_since < RAW_CROP_JOB_MS) return RAW_CROP_BUSY_MS;
            /* No end for a minute: the job is FAILED at once; lib/cardio keeps
             * the queue busy until stock returns the request that may still
             * read raw_crop_text. Writing stops until power-on, so that buffer
             * is never reused under it. */
            FM_Cardio_abandon(&raw_crop_job);
            raw_crop_abandoned++;
            raw_crop_halted = 1;
        }
        raw_crop_finish();
        if (raw_crop_halted || raw_crop_flush) {
            raw_crop_why = raw_crop_halted ? 1u : !save_data_raw_crop_file ? 2u : 8u;
            raw_crop_drop_all();
            return 0;
        }
    }
    if (raw_crop_head == raw_crop_tail) { raw_crop_quiet = raw_crop_timed = 0; return 0; }
    entry = &raw_crop_queue[raw_crop_tail & (RAW_CROP_QUEUE - 1)];
    raw_crop_why = raw_crop_halted ? 1u : !save_data_raw_crop_file ? 2u :
        entry->epoch != FM_Cardio_mediaEpoch() ? 8u : 0u;
    if (raw_crop_why) { raw_crop_drop_all(); return 0; }
    if (!raw_crop_timed) { raw_crop_since = now; raw_crop_timed = 1; }
    if (now - raw_crop_since >= RAW_CROP_GIVE_UP_MS) { raw_crop_why = 16u; raw_crop_drop_all(); return 0; }
    if (!FM_CameraState_recIdle()) raw_crop_held++;
    if (busy || !ready || !raw_crop_quiet_now()) { raw_crop_quiet = 0; return RAW_CROP_SAMPLE_MS; }
    if (++raw_crop_quiet < RAW_CROP_QUIET_SAMPLES) return RAW_CROP_SAMPLE_MS;
    /* Quiet on this very sample: submit now. */
    if (raw_crop_stage == RAW_CROP_IDLE) {
        for (i = 0; i < 9; ++i) raw_crop_pattern[i] = entry->name[i];
        raw_crop_pattern[9] = 'R'; raw_crop_pattern[10] = 'A'; raw_crop_pattern[11] = 'F';
        raw_crop_pattern[12] = 0;
        status = FM_Cardio_readAt(&raw_crop_job, entry->folder, raw_crop_pattern, raw_crop_head_bytes,
                                    RAW_CROP_HEAD_BYTES, 0);
        if (!status) raw_crop_stage = RAW_CROP_LISTING;
    } else {
        if (raw_crop_xmp(raw_crop_text, &entry->crop) != RAW_CROP_XMP_BYTES) {
            raw_crop_next(0);
            return RAW_CROP_BUSY_MS;
        }
        status = FM_Cardio_write(&raw_crop_job, FM_CardioEpochMedium(entry->epoch), entry->folder, entry->name, raw_crop_text,
                                  RAW_CROP_XMP_BYTES);
        if (!status) raw_crop_stage = RAW_CROP_WRITING;
    }
    /* A refused submission (another user's job, a stock gate) retries on the
     * next sample; the deadline above bounds it. */
    if (!status) raw_crop_job_since = now;
    return status ? RAW_CROP_SAMPLE_MS : RAW_CROP_BUSY_MS;
}

/* Timer thread: one step, then re-arm while there is work. A kick that raced
 * the disarm re-arms. */
static void raw_crop_tick(void)
{
    unsigned int next = raw_crop_step();
    if (next) { raw_crop_arm(next); return; }
    raw_crop_timer.running = 0;
    raw_crop_armed = 0;
    __sync_synchronize();
    if (raw_crop_head != raw_crop_tail && __sync_bool_compare_and_swap(&raw_crop_armed, 0, 1))
        raw_crop_arm(RAW_CROP_SAMPLE_MS);
}

/* SET UP > SAVE DATA SET-UP > RAW CROP FILE (save_data.raw_crop_file of
 * FUJIMOD/SETTINGS.JSN, ON by default). */
static const struct x70_setting_choice raw_crop_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const raw_crop_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(raw_crop_file_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(3), .label = "RAW CROP FILE",
    .file = &save_data_settings, .value = &save_data_raw_crop_file,
    .changed = FM_saveData_rawCropFileChanged,
    .choices = raw_crop_choices, .choice_labels = raw_crop_labels,
};
