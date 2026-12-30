/* RAW CROP FILE on the SD card bodies whose crop is the aspect ratio alone: the X-T20 2.11 (xt20-211) and the
 * X-S10 3.11 (xs10-311). The X70 mod (../raw_crop_file.c, ../README.md there) with the body's numbers taken from
 * its target: the L 3:2 frame (XPP_STILL_MAX_WIDTH x XPP_STILL_MAX_HEIGHT) and the file-name builder's extension
 * append (XPP_STILL_NAME_EXTENSION_CALL).
 *
 * SET UP > SAVE DATA SET-UP > RAW CROP FILE (ON by default) writes
 * DSCFnnnn.XMP beside every DSCFnnnn.RAF whose JPEG has an aspect-ratio crop,
 * so Lightroom opens the RAW with that crop. An XMP sidecar (lib/xmp-sidecar:
 * the 544-byte round-4 crop packet, or the same packet with playback marks
 * inside its Description) is written only for a shot the camera saved as a
 * RAW. No digital teleconverter window is composed here (the X-T20 has no
 * still digital teleconverter; no teleconverter mod is ported to the X-S10),
 * so the crop is the aspect ratio's: the rectangle the aspect-ratio mod gives
 * the JPEG (shape_aspect_ratio_current and image_aspect_encoder_window over
 * the L 3:2 frame; a camera 16:9 or 1:1 IMAGE SIZE reads as that ratio).
 *
 * Before writing, the existing sidecar is read (FM_Cardio_readAt, one 2,048-
 * byte read). A missing or empty file is absent (crop only); an OURS packet
 * keeps its pick, rating and captured marks and replaces the crop; a FOREIGN
 * file (anything else another writer made) is left alone and counted
 * (raw_crop_foreign). A failed read drops the entry, or retries when the job
 * was canceled like a failed write.
 *
 * Recording side: still_save_name_build appends the extension (".RAF" /
 * ".JPG", 5 bytes, text_append_counted) to the full path it just built. When
 * it appends ".RAF" the shot's folder and number are queued with the crop of
 * the current selection; nothing is written there, the RAF is still being
 * written. A 3:2 selection (no crop) queues nothing.
 *
 * Timer side (stock software timer from lib/lifetime, armed only while the
 * queue holds entries or a request is in flight; 250 ms samples): once the
 * camera is in idle live view (ui_mode REC, no capture or capture block, no RAW
 * backup, no open menu: lib/settings' save predicate on these bodies) with no
 * stock SD card I/O (FM_Cardio_stockBusy: open-file tokens, the media task and
 * its 2 s quiet, and where the body's gate has them a held request and a
 * pending format) for two samples in a row, the RAF's first 64 bytes are read
 * (FM_Cardio_readAt: it exists and is a RAF, so a sidecar never outlives a
 * failed photo), then the sidecar is written: the same gate and ON are
 * checked once more right before its open and, on a body with lib/cardio's
 * execution gate (the X-T20: FM_Cardio_writeChecked), again when stock's media
 * task executes that queued open, so a shot that starts in between cancels
 * before anything is created. Without that gate (the X-S10 and X-T4) the mod
 * asks itself and writes with FM_Cardio_write. SD card removal (media epoch), refused writes,
 * OFF, a failed request or a minute without a write drop entries; the photo
 * is never touched. A lost request (lib/cardio's request timeout, or no end for
 * 60 s) is abandoned and no sidecar is written again until power-on. A full
 * queue (a long burst) drops the newest crops.
 *
 * The sidecar is upper-case DSCFnnnn.XMP, as the X70 writes it: these bodies'
 * FAT layer has no lower-case-extension mechanism the mod can use, and Adobe
 * pairs the two names on a case-insensitive volume.
 */
#include "path.h"
#include "fm_xmp_sidecar.h"
#include "shape_aspect.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"
#include "x70mod.h"
#include "xpp_settings.h"

/* still_save_name_build's counted append (strncat). */
void text_append_counted(char *destination, const char *source, int count);
extern char still_save_name_build[];
int dispatch_elapsed_milliseconds(int start_ticks);
/* The idle-live-view predicate of lib/settings' saves and the SD card film and
 * recipes loaders (recipes/xpp/catalog.c "blocked"): REC, no capture or capture
 * block, no RAW backup, no open menu. */
extern volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;

/* The RAF's coordinate system: the L 3:2 frame the sidecar's edges are
 * normalized to, the target's largest still (6000 x 4000 on the X-T20,
 * 6240 x 4160 on the X-S10). */
#define RAW_CROP_WIDTH XPP_STILL_MAX_WIDTH
#define RAW_CROP_HEIGHT XPP_STILL_MAX_HEIGHT
#define RAW_CROP_QUEUE 8u               /* power of two */
#define RAW_CROP_QUIET_SAMPLES 2u
#define RAW_CROP_SAMPLE_MS 250u
#define RAW_CROP_BUSY_MS 50u
#define RAW_CROP_GIVE_UP_MS 60000u      /* an entry waits a minute at most */
/* A job not ended by then is abandoned (lib/cardio's own watchdog is 40 s). */
#define RAW_CROP_JOB_MS 60000u
#define RAW_CROP_FOLDER_BYTES 40u       /* FM_CardioJob.folder */
#define RAW_CROP_TEXT_BYTES 1024u       /* the encoded sidecar (crop and marks) */
#define RAW_CROP_XMP_READ_BYTES 2048u   /* an existing sidecar, whole DMA lines */
#define RAW_CROP_MISSING_STATUS 6       /* stock's open answer for a missing file */
#define RAW_CROP_HEAD_BYTES 64u         /* one DMA line (lib/cardio's read rule) */
#define RAW_CROP_HEAD_TRIES 8u          /* retries of a failed or short head read */
#define RAW_CROP_REC_MODE 3u            /* ui_modes.rec */

struct raw_crop_entry {
    char folder[RAW_CROP_FOLDER_BYTES]; /* DCIM\\100_FUJI */
    char name[13];                      /* "DSCF0001.XMP" */
    unsigned int epoch;
    struct FM_crop_rectangle crop;
    int8_t pick;                        /* kept from an existing sidecar */
    uint8_t rating;
    uint32_t captured;
};

/* Single producer (recording task), single consumer (timer). */
X70_SHARED static struct raw_crop_entry raw_crop_queue[RAW_CROP_QUEUE];
/* Not static: the walkthroughs and the task's own evidence read them. */
X70_SHARED volatile unsigned int raw_crop_head, raw_crop_tail;
X70_SHARED struct FM_CardioJob raw_crop_job;
/* lib/cardio's DMA rule: a write source starts on a 64-byte line; a read
 * destination covers whole lines. The two sidecar buffers are first used after
 * a photo is saved, so a body with a retained bulk region keeps them there, off
 * its SD card data region. */
static char raw_crop_text[RAW_CROP_TEXT_BYTES] X70_DATA_REGION_LATE(raw_crop_text)
    __attribute__((aligned(64)));
static char raw_crop_xmp_read[RAW_CROP_XMP_READ_BYTES] X70_DATA_REGION_LATE(raw_crop_xmp_read)
    __attribute__((aligned(64)));
X70_SHARED static char raw_crop_head_bytes[RAW_CROP_HEAD_BYTES] __attribute__((aligned(64)));
static char raw_crop_pattern[13];
enum { RAW_CROP_IDLE, RAW_CROP_LISTING, RAW_CROP_LISTED, RAW_CROP_READING, RAW_CROP_READY, RAW_CROP_WRITING };
X70_SHARED volatile int raw_crop_stage;
static unsigned int raw_crop_quiet;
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
 * canceled = writes the step or the execution gate stopped before the open;
 * abandoned / lost = requests given up by this mod's backstop / lib/cardio's
 * watchdog (either halts). */
X70_SHARED volatile unsigned int raw_crop_queued, raw_crop_written, raw_crop_dropped,
    raw_crop_held, raw_crop_abandoned, raw_crop_ticks, raw_crop_not_raf, raw_crop_lost,
    raw_crop_path_rejected, raw_crop_cancelled, raw_crop_proceeds, raw_crop_exec_cancelled,
    raw_crop_foreign;

/* The JPEG's crop, as the aspect-ratio mod builds it: the selected aspect over
 * the L 3:2 frame, width a multiple of 16, height of 8, left edge of 8 (the
 * encoder's own alignment, image_aspect_encoder_window). 0 when the selection
 * is 3:2 or the rectangle is the whole frame: no sidecar. */
static int raw_crop_geometry(struct FM_crop_rectangle *crop)
{
    image_aspect_ratio_t aspect = shape_aspect_ratio_current();
    struct image_aspect_bounds bounds;
    if (!image_aspect_encoder_window(aspect, RAW_CROP_WIDTH, RAW_CROP_HEIGHT, &bounds)) return 0;
    if (!bounds.width || !bounds.height ||
        bounds.left + bounds.width > RAW_CROP_WIDTH || bounds.top + bounds.height > RAW_CROP_HEIGHT)
        return 0;
    crop->left = (unsigned short)bounds.left;
    crop->top = (unsigned short)bounds.top;
    crop->right = (unsigned short)(bounds.left + bounds.width);
    crop->bottom = (unsigned short)(bounds.top + bounds.height);
    crop->width = (unsigned short)RAW_CROP_WIDTH;
    crop->height = (unsigned short)RAW_CROP_HEIGHT;
    return 1;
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
XPP_LATE_START(raw_crop_start);

/* Recording task: "A:\\DCIM\\100_FUJI\\DSCF0001.RAF" was just named. */
static void raw_crop_named(const char *path)
{
    struct raw_crop_entry *entry;
    unsigned int head = raw_crop_head;
    if (raw_crop_halted) return;
    if (head - raw_crop_tail >= RAW_CROP_QUEUE) { raw_crop_dropped++; return; }
    entry = &raw_crop_queue[head & (RAW_CROP_QUEUE - 1)];
    entry->pick = 0;
    entry->rating = 0;
    entry->captured = 0;
    if (!raw_crop_split(path, entry->folder, RAW_CROP_FOLDER_BYTES, entry->name)) {
        raw_crop_path_rejected++;
        return;
    }
    if (!raw_crop_geometry(&entry->crop)) return;
    entry->epoch = FM_Cardio_mediaEpoch();
    __sync_synchronize();
    raw_crop_head = head + 1;
    raw_crop_queued++;
    raw_crop_kick();
}

/* still_save_name_build's append of the extension (".RAF" / ".JPG", 5 bytes)
 * to the path just built; the target names the call's offset (X-T20 +0x434,
 * X-S10 +0x50c). */
#ifndef XPP_STILL_NAME_EXTENSION_CALL
#error "raw-crop-file: the target names still_save_name_build's extension append (XPP_STILL_NAME_EXTENSION_CALL)"
#endif
static void raw_crop_append_extension(char *destination, const char *source, int count)
{
    text_append_counted(destination, source, count);
    if (save_data_raw_crop_file && source[0] == '.' && source[1] == 'R' && source[2] == 'A' && source[3] == 'F')
        raw_crop_named(destination);
}
FM_HOOK_BL((unsigned int)still_save_name_build + XPP_STILL_NAME_EXTENSION_CALL, raw_crop_append_extension);

/* Idle live view, without sampling lib/cardio: a plain read of stock's bytes,
 * callable from the media task (the execution gate). */
static int raw_crop_idle_peek(void)
{
    return ui_mode == RAW_CROP_REC_MODE && (ui_capture_state == 0 || ui_capture_state == 2) &&
           !ui_capture_block && !raw_backup_flag && !menu_open;
}

/* The gate of every step: idle live view and no stock card I/O. */
static int raw_crop_quiet_now(void)
{
    return raw_crop_idle_peek() && !FM_Cardio_stockBusy();
}

/* lib/cardio, right before the open is submitted (this timer), and on a body
 * with cardio/exec-gate again when stock's media task executes that open
 * (job->executing): a capture, a shot window, REC leaving idle or OFF since the
 * sample cancels it before anything is created. On the media task only reads. */
static int raw_crop_proceed(struct FM_CardioJob *job)
{
    if (job->executing) {
        if (save_data_raw_crop_file && raw_crop_idle_peek()) return 1;
        raw_crop_exec_cancelled++;
        return 0;
    }
    if (save_data_raw_crop_file && raw_crop_quiet_now()) {
        raw_crop_proceeds++;
        return 1;
    }
    raw_crop_cancelled++;
    return 0;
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
 * READING fetches an existing sidecar and keeps its marks only when it is
 * ours, then WRITING makes the sidecar in one write. A cancelled read or write
 * waits for the next quiet spell; any other failure drops the entry. */
static void raw_crop_finish(void)
{
    int done = raw_crop_job.state == FM_CARDIO_DONE;
    /* lib/cardio took a request of the job as lost (its request timeout is
     * latched in job->lost even when the job then ended DONE), or its watchdog
     * failed it: stock may still serve that request and read raw_crop_text, so
     * this is an abandon too (nothing more until power-on). */
    if (raw_crop_job.lost || (!done && raw_crop_job.status == FM_CARDIO_TIMED_OUT)) {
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
    if (raw_crop_stage == RAW_CROP_READING) {
        struct raw_crop_entry *entry = &raw_crop_queue[raw_crop_tail & (RAW_CROP_QUEUE - 1)];
        struct FM_XmpSidecar sidecar;
        if (done) {
            int decoded = FM_XmpSidecar_decode(raw_crop_xmp_read, (unsigned int)raw_crop_job.length, &sidecar);
            if (decoded == FM_XMP_SIDECAR_OURS) {
                entry->pick = sidecar.pick;
                entry->rating = sidecar.rating;
                entry->captured = sidecar.captured;
            } else if (decoded == FM_XMP_SIDECAR_FOREIGN) {
                raw_crop_foreign++;
                raw_crop_next(0);
                return;
            }
            raw_crop_stage = RAW_CROP_READY;
            return;
        }
        if (raw_crop_job.status == RAW_CROP_MISSING_STATUS) {
            raw_crop_stage = RAW_CROP_READY;
            return;
        }
        if (raw_crop_job.status == FM_CARDIO_CANCELED) {
            raw_crop_stage = RAW_CROP_LISTED;
            raw_crop_quiet = 0;
            return;
        }
        raw_crop_next(0);
        return;
    }
    if (raw_crop_stage == RAW_CROP_WRITING && !done && raw_crop_job.status == FM_CARDIO_CANCELED) {
        raw_crop_stage = RAW_CROP_READY;
        raw_crop_quiet = 0;
        return;
    }
    raw_crop_next(raw_crop_stage == RAW_CROP_WRITING && done);
}

/* Returns the next sample delay, or 0 when there is nothing left to do. */
static unsigned int raw_crop_step(void)
{
    struct raw_crop_entry *entry;
    unsigned int i, now = (unsigned int)dispatch_elapsed_milliseconds(0);
    int status, ready, busy, xmp_length;
    raw_crop_clock = now;
    raw_crop_ticks++;
    /* Sample first: lib/cardio's watchdog, its recorded callbacks and the
     * removal epoch only advance when presence and the queue are sampled. */
    ready = FM_Cardio_ready();
    busy = FM_Cardio_busy();
    if (raw_crop_stage == RAW_CROP_LISTING || raw_crop_stage == RAW_CROP_READING ||
        raw_crop_stage == RAW_CROP_WRITING) {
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
    if (!raw_crop_idle_peek()) raw_crop_held++;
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
    } else if (raw_crop_stage == RAW_CROP_LISTED) {
        status = FM_Cardio_readAt(&raw_crop_job, entry->folder, entry->name, raw_crop_xmp_read,
                                    RAW_CROP_XMP_READ_BYTES, 0);
        if (!status) raw_crop_stage = RAW_CROP_READING;
    } else {
        struct FM_XmpSidecar sidecar;
        FM_XmpSidecar_clear(&sidecar);
        if (FM_XmpSidecar_setCrop(&sidecar, &entry->crop) != 0) {
            raw_crop_next(0);
            return RAW_CROP_BUSY_MS;
        }
        sidecar.pick = entry->pick;
        sidecar.rating = entry->rating;
        sidecar.captured = entry->captured;
        xmp_length = FM_XmpSidecar_encode(&sidecar, raw_crop_text, RAW_CROP_TEXT_BYTES);
        if (xmp_length <= 0) {
            raw_crop_next(0);
            return RAW_CROP_BUSY_MS;
        }
        if (FM_Cardio_supports(FM_CARDIO_CHECKED_WRITES)) {
            status = FM_Cardio_writeChecked(&raw_crop_job, FM_CardioEpochMedium(entry->epoch), entry->folder,
                                              entry->name, raw_crop_text, xmp_length, raw_crop_proceed, 0);
        } else {
            /* Without lib/cardio's execution gate the last question is asked here, right before the open. */
            raw_crop_job.executing = 0;
            if (!raw_crop_proceed(&raw_crop_job)) { raw_crop_quiet = 0; return RAW_CROP_SAMPLE_MS; }
            status = FM_Cardio_write(&raw_crop_job, FM_CardioEpochMedium(entry->epoch), entry->folder, entry->name,
                                       raw_crop_text, xmp_length);
        }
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
 * FUJIMOD/SETTINGS.JSN, ON by default). A lib/menu item, as on the X100F: the
 * X70 menu-tree declarations build no row on these bodies. Where menu-order
 * is built it places the row after FORMAT CARD NAME. */
static const struct x70_setting_choice raw_crop_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const raw_crop_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(raw_crop_file_item, VALUE) = {
#ifdef XPP_ASSIGN_RAW_ICON
    .icon_resource = XPP_ASSIGN_RAW_ICON,
#endif
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(3), .label = "RAW CROP FILE",
    .file = &save_data_settings, .value = &save_data_raw_crop_file,
    .changed = FM_saveData_rawCropFileChanged,
    .choices = raw_crop_choices, .choice_labels = raw_crop_labels, .set_up_reset = 1,
};
