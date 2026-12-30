/* RAW CROP FILE on the X100F 2.12 (x100f-212): the X70 mod (the X70 version @7d3301162d,
 * ../README.md there) ported. An XMP sidecar (DSCFnnnn.xmp, ../xmp.c: the 544-byte round-4 packet)
 * beside every cropped RAF, so Lightroom opens the RAW with the in-camera crop: the aspect inside the
 * FOCAL LENGTH (stock digital teleconverter) window.
 *
 * Recording side: still_save_name_build 0x15c2ce8 (the X70's record_process_capture_dimensions) appends
 * the extension to the still_name_door path with text_append_counted at +0x434. When it appends ".RAF",
 * the shot's crop is queued with the file's folder and name (the teleconverter window from the still context
 * that owns that name buffer). Nothing is written there: the RAF is still
 * being written. With nothing to crop (3:2, 35mm) nothing is queued.
 *
 * Timer side (stock software timer, armed only while the queue holds entries or a request is in flight;
 * 250 ms samples): once the camera is in idle live view (FM_Cardio_recIdle: REC, ui m70 4, no capture,
 * outside the shot window and REC settling) with no stock card I/O (FM_Cardio_stockBusy) for two
 * samples in a row, the RAF's first 64 bytes are read (FM_Cardio_readAt: it exists and is a RAF, so a
 * sidecar never outlives a failed photo; the X100F has no folder listing, XPP_CARDIO_NO_LIST), then the
 * sidecar is written with FM_Cardio_writeChecked: the same gate and ON are checked once more right
 * before its open, the first request that can create anything (a mode-1 open, stock mode 1 replaces an
 * orphan of the same number), and once more when stock's media task executes that queued open
 * (cardio/exec-gate: a capture, OFF or REC leaving idle between the submission and the execution gets the open
 * rejected before it touches the card; the entry waits for the next quiet spell). A capture after the open
 * holds the request chain (lib/cardio's shot window, XPP_CARDIO_TASK_ISSUE) instead of the write. Card removal (media epoch), refused writes, OFF, a
 * nearly full card, a failed request or ten minutes without a write drop entries; the photo is never
 * touched. A lost request (lib/cardio's request timeout, latched in job->lost even when a read then recovered,
 * or no end for 60 s) is abandoned and no sidecar is written again until power-on. A full queue (a long burst) drops the newest crops.
 *
 * Lower-case extension: stock's FAT layer writes upper-case 8.3 names only. The X70 sets the Windows NT
 * lower-case-extension flag (entry byte 0x0C bit 4) with a hook on fs_commit_directory_entry's callers.
 * The X100F's twin is 0x96dd30 (callers 0x968e40 / 0x969018), in the rt-8f0 unit that no card word may
 * patch (cardkit EARLY/SEG6/SEG7 classes) and out of BL reach of the mod region. Instead, the write's
 * closing step (lib/cardio, on this timer between the write's callback and the close request, while no
 * request of the job is in flight) sets the bit in the open slot's own copy of the entry: the slot stock mapped
 * to the job's handle (XPP_FS_HANDLE_MAP), checked for 'w' mode, the card's device and the 11-byte name
 * (XPP_FS_SLOTS), and the close carries the written size, so the close handler
 * commits that entry through 0x969018, which keeps byte 0x0C (0x968e40 would clear it). Not on exFAT
 * (volume_kind 3, entries packed differently): there the name stays DSCF0453.XMP.
 */
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_shot.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"
#include "xpp_settings.h"
#include "shape_aspect.h"
#include "raw_crop_xmp.h"

/* still_save_name_build's counted append (strncat). */
void text_append_counted(char *destination, const char *source, int count);
extern char still_save_name_build[];
int dispatch_elapsed_milliseconds(int start_ticks);
extern volatile unsigned char input_aspect[];   /* BKUP_ASPECT: 1 3:2, 2 16:9, 3 1:1 (0 4:3: not on this body) */
extern int *volatile storage_context_slot;

/* The frame Lightroom shows for an X100F RAF: the RAF's active area (record 0x111: 4000 x 6000 at 0x110's
 * 16, 16 inside the 6160 x 4032 sensor; DSCF6620.RAF, Adobe 6000 x 4000). */
#define RAW_CROP_WIDTH 6000u
#define RAW_CROP_HEIGHT 4000u
#define RAW_CROP_QUEUE 8u               /* power of two */
#define RAW_CROP_QUIET_SAMPLES 2u
#define RAW_CROP_SAMPLE_MS 250u
#define RAW_CROP_BUSY_MS 50u
#define RAW_CROP_GIVE_UP_MS 600000u     /* an entry waits ten minutes at most */
/* A job not ended by then is abandoned. lib/cardio ends a lost request first (XPP_CARDIO_REQUEST_TIMEOUT_MS, 5 s of media
 * quiet; its 40 s job watchdog), which halts as well (raw_crop_finish); a chain its shot window holds (XPP_CARDIO_TASK_ISSUE:
 * a burst right after the open) is not lost, so this backstop is longer than those (the X70's is 10 s). */
#define RAW_CROP_JOB_MS 60000u
#define RAW_CROP_FAT_EXFAT 3u           /* FsVolumeDescriptor.volume_kind */
#define RAW_CROP_NT_LOWER_EXTENSION 0x10u
/* Free space kept for photos: two X100F RAFs (about 50 MB each, uncompressed). */
#define RAW_CROP_RESERVE_BYTES (128u << 20)
#define RAW_CROP_HEAD_BYTES 64u         /* one DMA line (lib/cardio's read rule) */

struct raw_crop_entry {
    char folder[14];                    /* "DCIM\\100_FUJI" */
    char name[13];                      /* "DSCF0453.XMP" */
    char drive;
    unsigned int epoch;
    struct FM_crop_rectangle crop;
};

/* Single producer (recording task), single consumer (timer). */
X70_SHARED static struct raw_crop_entry raw_crop_queue[RAW_CROP_QUEUE];
/* Not static: the walkthroughs and a local hook harness read them. */
X70_SHARED volatile unsigned int raw_crop_head, raw_crop_tail;
X70_SHARED struct FM_CardioJob raw_crop_job;
/* lib/cardio's DMA rule: a write source starts on a 64-byte line; a read destination covers whole lines. */
X70_SHARED static char raw_crop_text[RAW_CROP_XMP_BYTES] __attribute__((aligned(64)));
X70_SHARED static char raw_crop_head_bytes[RAW_CROP_HEAD_BYTES] __attribute__((aligned(64)));
static char raw_crop_pattern[13];
/* The 11-byte FAT name of the sidecar being written; [0] == 0 when disarmed. */
X70_SHARED volatile unsigned char raw_crop_closing[11];
enum { RAW_CROP_IDLE, RAW_CROP_LISTING, RAW_CROP_LISTED, RAW_CROP_WRITING };
X70_SHARED volatile int raw_crop_stage;
static unsigned int raw_crop_quiet;
static unsigned int raw_crop_since;     /* ms the head entry began waiting, once raw_crop_timed */
static int raw_crop_timed;
/* ms the request in flight was submitted, and of the last tick. */
X70_SHARED volatile unsigned int raw_crop_job_since, raw_crop_clock;
static int raw_crop_flush;              /* drop every entry once the request in flight ends */
/* A request was abandoned: nothing more is queued or written until power-on. */
X70_SHARED volatile unsigned int raw_crop_halted;
/* Why the queue was last dropped: 1 halted, 2 OFF, 4 writes refused, 8 another card, 16 ten minutes. */
X70_SHARED volatile unsigned int raw_crop_why;
/* Diagnostics: held = samples refused because the camera was not in idle live view; canceled = writes
 * the last check stopped before the open; exec_cancelled = opens the check at their execution on the media task
 * stopped (cardio/exec-gate); slot_misses = closing steps that found no open slot for the job's handle with the
 * sidecar's name; lowered = entries given the lower-case flag; overlap = closing
 * steps that ran outside idle live view; zoom_code = the still context's zoom code of the last RAF; abandoned /
 * lost = requests given up by this mod's 60 s backstop / lib/cardio's request timeout (either halts). */
X70_SHARED volatile unsigned int raw_crop_queued, raw_crop_written, raw_crop_dropped, raw_crop_lowered,
    raw_crop_full, raw_crop_held, raw_crop_cancelled, raw_crop_overlap, raw_crop_abandoned, raw_crop_proceeds,
    raw_crop_ticks, raw_crop_zoom_code, raw_crop_not_raf, raw_crop_lost, raw_crop_exec_cancelled, raw_crop_slot_misses;

/* The stock digital teleconverter (FOCAL LENGTH 50mm / 70mm) of the shot being named: the still context's zoom code
 * (XPP_RAW_CROP_ZOOM_*, x100f-212.h; the context is found from the name buffer the append writes into) as the width
 * the pipeline keeps, of 6000. An unknown code counts as no teleconverter. */
static unsigned int raw_crop_zoom_width(const char *name)
{
    unsigned int code = *(const volatile unsigned short *)(name - XPP_RAW_CROP_NAME_IN_CONTEXT + XPP_RAW_CROP_ZOOM_CODE);
    raw_crop_zoom_code = code;
    if (code != XPP_RAW_CROP_ZOOM_CODE_1 && code != XPP_RAW_CROP_ZOOM_CODE_2) return RAW_CROP_WIDTH;
    return RAW_CROP_WIDTH - XPP_RAW_CROP_ZOOM_UNIT * code;
}

/* The aspect the JPEG has: the camera's own (IMAGE SIZE 16:9 / 1:1) when it is not 3:2, else the
 * ASPECT RATIO selection that aspect-ratio/xpp crops a 3:2 JPEG to (capture.c). */
static image_aspect_ratio_t raw_crop_aspect(void)
{
    switch (input_aspect[0]) {
    case 2: return IMAGE_ASPECT_RATIO(16, 9);
    case 3: return IMAGE_ASPECT_RATIO(1, 1);
    default: return shape_aspect_ratio_current();
    }
}

/* The teleconverter window, centered in the full frame, then the aspect crop inside it with the bounds
 * the JPEG crop uses (image_aspect_bounds_for, 2-pixel alignment); at 3:2 the window itself. Returns 0
 * for a full 3:2 frame: no sidecar. */
static int raw_crop_geometry(struct FM_crop_rectangle *crop, unsigned int zoom_width)
{
    image_aspect_ratio_t aspect = raw_crop_aspect();
    struct FM_capture_crop capture = {zoom_width ? zoom_width : RAW_CROP_WIDTH,
        RAW_CROP_WIDTH, aspect.width, aspect.height};
    return FM_capture_crop_bounds(&capture, RAW_CROP_WIDTH, RAW_CROP_HEIGHT, crop);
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
/* Recording task: start the timer unless it is armed; the tick re-arms itself while it has work. */
static void raw_crop_kick(void)
{
    if (raw_crop_timer.hold > 0 && __sync_bool_compare_and_swap(&raw_crop_armed, 0, 1)) raw_crop_arm(RAW_CROP_SAMPLE_MS);
}
/* The timer's registry entry is taken once on the ui task (late start), so the recording task's first
 * kick never touches lib/lifetime's registry. TEARDOWN stops a pending one-shot. */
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

/* Recording task: "X:\\DCIM\\NNNSSSSS\\DSCFnnnn.RAF" was just named. */
static void raw_crop_named(const char *path)
{
    struct raw_crop_entry *entry;
    unsigned int head = raw_crop_head, i;
    if (raw_crop_halted) return;
    if (path[1] != ':' || path[2] != '\\' || path[7] != '\\' || path[16] != '\\' || path[25] != '.' || path[29]) return;
    if (head - raw_crop_tail >= RAW_CROP_QUEUE) { raw_crop_dropped++; return; }
    entry = &raw_crop_queue[head & (RAW_CROP_QUEUE - 1)];
    if (!raw_crop_geometry(&entry->crop, raw_crop_zoom_width(path))) return;
    for (i = 0; i < 13; ++i) entry->folder[i] = path[3 + i];
    entry->folder[13] = 0;
    for (i = 0; i < 9; ++i) entry->name[i] = path[17 + i];
    entry->name[9] = 'X'; entry->name[10] = 'M'; entry->name[11] = 'P'; entry->name[12] = 0;
    entry->drive = path[0];
    entry->epoch = FM_Cardio_mediaEpoch();
    __sync_synchronize();
    raw_crop_head = head + 1;
    raw_crop_queued++;
    raw_crop_kick();
}

/* still_save_name_build +0x434: the append of the extension (".RAF" / ".JPG", 5 bytes) to the name. */
static void raw_crop_append_extension(char *destination, const char *source, int count)
{
    text_append_counted(destination, source, count);
    if (save_data_raw_crop_file && source[0] == '.' && source[1] == 'R' && source[2] == 'A' && source[3] == 'F')
        raw_crop_named(destination);
}
FM_HOOK_BL((unsigned int)still_save_name_build + 0x434u, raw_crop_append_extension);

/* The gate of every step: idle live view, no stock card I/O or shot/scan/settling window. */
static int raw_crop_quiet_now(void)
{
    return FM_Cardio_recIdle() && !FM_Cardio_stockBusy();
}

/* lib/cardio, right before the open is submitted (this timer), and again when stock's media task executes that
 * open (job->executing; cardio/exec-gate): a capture, a shot window, REC leaving idle or OFF since the sample
 * cancels it before anything is created. On the media task only reads (FM_Cardio_recIdlePeek). */
static int raw_crop_proceed(struct FM_CardioJob *job)
{
    if (job->executing) {
        if (save_data_raw_crop_file && FM_Cardio_recIdlePeek()) return 1;
        raw_crop_closing[0] = 0;
        raw_crop_exec_cancelled++;
        return 0;
    }
    if (save_data_raw_crop_file && raw_crop_quiet_now()) {
        raw_crop_proceeds++;
        return 1;
    }
    raw_crop_closing[0] = 0;
    raw_crop_cancelled++;
    return 0;
}

/* lib/cardio, after the whole text was written and before the close (this timer; no request of the job
 * in flight): the lower-case-extension flag in the open slot's copy of the entry (XPP_FS_SLOTS), which
 * the sized close commits through 0x969018. Only a FAT volume, only that 11-byte name in 'w' mode. */
static void raw_crop_closing_step(struct FM_CardioJob *job)
{
    const volatile unsigned int *context = (const volatile unsigned int *)READ(storage_context_slot);
    const volatile unsigned int *map = (const volatile unsigned int *)XPP_FS_HANDLE_MAP;
    unsigned char *volumes = *(unsigned char *const volatile *)XPP_FS_VOLUMES;
    unsigned char *slots = *(unsigned char *const volatile *)XPP_FS_SLOTS;
    unsigned int last = *(const volatile unsigned int *)XPP_FS_SLOT_LAST, slot = 0, i;
    volatile unsigned char *descriptor;
    int device;
    if (!raw_crop_closing[0] || !context || !volumes || !slots || last > 64 || !job->handle) goto done;
    device = (int)context[0x114 / 4];
    if (device < 0 || device > 2 || volumes[device * 0xa4 + 0x4b] == RAW_CROP_FAT_EXFAT) goto done;
    /* The slot stock opened for this job's handle (its completion token), not the first one that looks alike. */
    for (i = 0; i < 16 && !slot; ++i)
        if (map[2 * i + 1] == (unsigned int)job->handle) slot = map[2 * i];
    descriptor = slots + (slot - 1u) * 0xe00u;
    if (slot - 1u > last || *(volatile int *)descriptor == -1 || descriptor[0x84] != 'w' ||
        *(volatile int *)(descriptor + 0x24) != device) {
        raw_crop_slot_misses++;
        goto done;
    }
    for (i = 0; i < 11 && descriptor[0x44 + i] == raw_crop_closing[i]; ++i) {}
    if (i < 11) { raw_crop_slot_misses++; goto done; }
    __sync_synchronize();
    descriptor[0x50] |= RAW_CROP_NT_LOWER_EXTENSION;
    __sync_synchronize();
    raw_crop_lowered++;
    if (!FM_Cardio_recIdle()) raw_crop_overlap++;
done:
    raw_crop_closing[0] = 0;
}

/* The FAT layer's live free-cluster count (fs_get_device_summary 0x96a9e8 reads the same words), so the
 * sidecar never takes space a photo needs. */
static int raw_crop_room(void)
{
    const volatile unsigned int *context = (const volatile unsigned int *)READ(storage_context_slot);
    const unsigned char *volumes = *(const unsigned char *const volatile *)XPP_FS_VOLUMES;
    const volatile unsigned char *volume;
    unsigned int cluster_bytes;
    int device;
    if (!context || !volumes) return 0;
    device = (int)context[0x114 / 4];
    if (device < 0 || device > 2) return 0;
    volume = volumes + device * 0xa4;
    cluster_bytes = (unsigned int)*(const volatile unsigned short *)(volume + 0x48) *
                    *(const volatile unsigned short *)(volume + 0x1c);
    return cluster_bytes && *(const volatile unsigned int *)(volume + 0x40) > RAW_CROP_RESERVE_BYTES / cluster_bytes;
}

static void raw_crop_drop_all(void)
{
    raw_crop_closing[0] = 0;
    raw_crop_dropped += raw_crop_head - raw_crop_tail;
    raw_crop_tail = raw_crop_head;
    raw_crop_stage = RAW_CROP_IDLE;
    raw_crop_quiet = raw_crop_timed = 0;
    raw_crop_flush = 0;
}

static void raw_crop_next(int written)
{
    if (written) raw_crop_written++;
    else raw_crop_dropped++;
    raw_crop_stage = RAW_CROP_IDLE;
    raw_crop_quiet = raw_crop_timed = 0;
    raw_crop_tail++;
}

/* One job at a time: LIST reads the RAF's head (it exists and is a RAF), WRITE makes the sidecar in one
 * write and one sized close. A write the last check canceled waits for the next quiet spell; any other
 * failure drops the entry. Every end disarms the closing step. */
static void raw_crop_finish(void)
{
    int done = raw_crop_job.state == FM_CARDIO_DONE;
    raw_crop_closing[0] = 0;
    /* lib/cardio took a request of the job as lost (XPP_CARDIO_REQUEST_TIMEOUT_MS; job->lost is latched even when the
     * job then ended DONE: a read's lost close keeps the read's status, a read's lost open or transfer is retried),
     * or its watchdog failed it: stock may still serve that request and read raw_crop_text, so this is an abandon
     * too (nothing more until power-on). */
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
        if (done) raw_crop_not_raf++;
    }
    if (raw_crop_stage == RAW_CROP_WRITING && !done && raw_crop_job.status == FM_CARDIO_CANCELED) {
        raw_crop_stage = RAW_CROP_LISTED;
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
    int status, ready, busy;
    raw_crop_clock = now;
    raw_crop_ticks++;
    /* Sample first: cardio's watchdog, its recorded callbacks and the removal epoch only advance when
     * presence and the queue are sampled. */
    ready = FM_Cardio_ready();
    busy = FM_Cardio_busy();
    if (raw_crop_stage == RAW_CROP_LISTING || raw_crop_stage == RAW_CROP_WRITING) {
        if (raw_crop_job.state == FM_CARDIO_BUSY) {
            entry = &raw_crop_queue[raw_crop_tail & (RAW_CROP_QUEUE - 1)];
            if (!save_data_raw_crop_file || entry->epoch != FM_Cardio_mediaEpoch())
                raw_crop_flush = 1;
            if (now - raw_crop_job_since < RAW_CROP_JOB_MS) return RAW_CROP_BUSY_MS;
            /* No end for 60 s: the job is FAILED at once; cardio keeps the queue (FM_Cardio_busy) until
             * stock returns the request that may still read raw_crop_text, for at most 10 s. Writing
             * stops until power-on, so that buffer is never reused under it. */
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
    /* A removal advances the media epoch (sampled above); a card that is only momentarily not ready (no
     * current device) is waited for. */
    raw_crop_why = raw_crop_halted ? 1u : !save_data_raw_crop_file ? 2u :
        entry->epoch != FM_Cardio_mediaEpoch() ? 8u : 0u;
    if (raw_crop_why) { raw_crop_drop_all(); return 0; }
    if (!raw_crop_timed) { raw_crop_since = now; raw_crop_timed = 1; }
    if (now - raw_crop_since >= RAW_CROP_GIVE_UP_MS) { raw_crop_why = 16u; raw_crop_drop_all(); return 0; }
    if (!FM_Cardio_recIdle()) raw_crop_held++;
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
        if (!raw_crop_room()) raw_crop_full++;
        if (!raw_crop_room() || raw_crop_xmp(raw_crop_text, &entry->crop) != RAW_CROP_XMP_BYTES) {
            raw_crop_next(0);
            return RAW_CROP_BUSY_MS;
        }
        for (i = 1; i < 8; ++i) raw_crop_closing[i] = (unsigned char)entry->name[i];
        raw_crop_closing[8] = 'X'; raw_crop_closing[9] = 'M'; raw_crop_closing[10] = 'P';
        raw_crop_closing[0] = (unsigned char)entry->name[0];
        status = FM_Cardio_writeChecked(&raw_crop_job, FM_CardioEpochMedium(entry->epoch), entry->folder, entry->name, raw_crop_text,
                                          RAW_CROP_XMP_BYTES, raw_crop_proceed, raw_crop_closing_step);
        if (status) raw_crop_closing[0] = 0;
        else raw_crop_stage = RAW_CROP_WRITING;
    }
    /* A refused submission (another user's job, a stock gate) retries on the next sample; the ten-minute
     * deadline above bounds it. */
    if (!status) raw_crop_job_since = now;
    return status ? RAW_CROP_SAMPLE_MS : RAW_CROP_BUSY_MS;
}

/* Timer thread: one step, then re-arm while there is work. A kick that raced the disarm re-arms. */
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

/* SET UP > SAVE DATA SET-UP > RAW CROP FILE (save_data.raw_crop_file of FUJIMOD/SETTINGS.JSN, ON by
 * default; written only when OFF). */
static const struct x70_setting_choice raw_crop_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const raw_crop_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(raw_crop_file_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(3), .label = "RAW CROP FILE",
    .file = &save_data_settings, .value = &save_data_raw_crop_file,
    .changed = FM_saveData_rawCropFileChanged,
    .choices = raw_crop_choices, .choice_labels = raw_crop_labels,
};
