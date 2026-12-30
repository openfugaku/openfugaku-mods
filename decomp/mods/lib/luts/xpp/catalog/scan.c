/* Scan FUJIMOD\LUTS and one level of group folders into the catalog, on the
 * card film loader's schedule: a boot hook starts one timer, card events and
 * lut_catalog_rescan() kick it, and a run starts card work only in idle REC.
 * One card job at a time machine-wide; a busy card retries at the next tick.
 *
 * A prepared stem is validated as the film loader validates a card film: the
 * document through the film schema codec, the companion through its FML1
 * header, the exact 17^3 node size and both CRCs, including the film
 * document's CRC over the bytes read. A hardware-mode document carries its
 * whole recipe and needs no companion (a stray one beside it is ignored). A
 * .CUB contributes only its header. */
#pragma GCC target("general-regs-only")
#include <string.h>
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "fm_log.h"
#include "x70_checksum.h"
#include "fm_lut_catalog_access.h"
#include "internal.h"
#include "../../include/fm_lut_journal.h"
#include "xpp_stock_entry.h"

FM_EVENT_DEFINE(FM_LutEngineStartupLoadingAsked);

#define FOLDER_ROOT "FUJIMOD\\LUTS"
#define LIST_CAPACITY (FM_LUT_CATALOG_FILE_LIMIT + FM_LUT_JOURNAL_SLOTS)
#define GROUPS 12
#define READ_BYTES 4096                 /* one DMA-safe card buffer, 64-byte aligned */
#define CUB_HEADER_BYTES 2048
#define TICK_MS 300                     /* idle-gate wait and retry */
#define STARTUP_WAIT_TICKS 27            /* first scan waits at most ~8 s for the engine */
#define POLL_MS 10                      /* next step once a card job of ours finished */
#define RETRY_TICKS 10
#define BUSY_LIMIT (60000 / POLL_MS)

#define LUT_BLOB_BYTES ((unsigned int)FM_CARD_FILM_LUT_BYTES)
#define LUT_BLOB_NODES ((unsigned int)FM_CARD_FILM_LUT_NODES)
#define LUT_BLOB_MAGIC 0x314c4d46u      /* "FML1" */

/* Attributes: 0x08 volume label, 0x10 directory. */
#define ATTRIBUTE_NON_FILE 0x18

enum {
    SCAN_WAIT, SCAN_GROUPS_START, SCAN_GROUPS, SCAN_LIST_START, SCAN_LIST,
    SCAN_STEMS, SCAN_JSN, SCAN_BLOB, SCAN_CUB, SCAN_DONE,
    SCAN_JOURNAL_NEXT, SCAN_JOURNAL_READ, SCAN_JOURNAL_DELETE
};

struct lut_scan {
    int state, ticks, busy_ticks, job_started;
    int failures, retry_ticks, reload_request, root_done;
    int errors, overflow, ignored;
    unsigned int epoch;
    char groups[GROUPS][LUT_GROUP_BYTES];
    int group_count, group_next;
    char folder[40];
    char group[LUT_GROUP_BYTES];
    int journal_next, journal_index, journal_delete, journal_failed, journal_files, list_complete;
    char journal_stem[9];
    int index, count;                   /* position in the finished listing */
    char stem[9];
    int has_jsn, has_lut, has_js4, has_lu4, has_cub, cub_done;
    unsigned int jsn_bytes, lut_bytes, js4_bytes, lu4_bytes, cub_bytes;
    int bases, broken;
    char name[LUT_NAME_BYTES];
    int has_name;
    char short_name[LUT_SHORT_BYTES];
    int has_short;
    char description[LUT_DESCRIPTION_BYTES];
    unsigned char input, edge;
    int unknown_modes;
    int base;
    char jsn_file[13], lut_file[13], js4_file[13], lu4_file[13], cub_file[13];
    unsigned int jsn_crc, nodes_crc, blob_crc, blob_size, blob_offset;
};

X70_SHARED static struct lut_scan scan;
X70_SHARED static struct FM_CardioJob job;
X70_SHARED static struct FM_CardioEntry listing[LIST_CAPACITY];
/* Read destination for stock DMA; shared, one whole set of 64-byte lines. */
X70_SHARED static char text[READ_BYTES] __attribute__((aligned(64)));
X70_SHARED static struct x70_timer timer;
X70_SHARED static int started;
static int scanned_once;
/* The LUT engine, when linked: 1 while it loads the saved LUT at power-on. */
static unsigned int scheduling;
X70_SHARED static unsigned int conversion_active, conversion_refresh;

/* The card film loader's idle gate (lib/settings, films/files): REC with no
 * capture in progress, no capture block or RAW/backup work, no menu open. */
#ifdef A7_CARD_TARGET
extern volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;
static int rec_idle(void)
{
    unsigned int status = ui_capture_state;
    return (ui_mode == 3 || (ui_mode == 5 && conversion_refresh)) &&
        (status == 0 || status == 2) && ui_capture_block == 0 &&
        raw_backup_flag == 0 && (!menu_open || conversion_refresh);
}
#else
static int rec_idle(void)
{
    return 0;
}
#endif

static int busy_job(void)
{
    return FM_cardioActive == &job && job.state == FM_CARDIO_BUSY;
}

static void enter(int state)
{
    scan.state = state;
    scan.job_started = 0;
}

static int schedule(unsigned int ms)
{
    int status;
    if (!__sync_bool_compare_and_swap(&scheduling, 0, 1))
        return 1;
    if (timer.running)
        (void)x70_timer_stop(&timer);
    status = x70_timer_start(&timer, X70_TIMER_ONESHOT, ms, FM_LutScan_run);
    __sync_lock_release(&scheduling);
    return status ? -1 : 1;
}

static unsigned int round_lines(unsigned int length)
{
    length = (length + 63u) & ~63u;
    return length ? length : 64u;
}

/* ---- listings ---- */

/* The root's subdirectories are the group folders: FM_Cardio_listFolders
 * fills `listing` and job.count; keep them sorted, without duplicates, up to
 * GROUPS. A group folder name must fit GROUPS bytes as the header specifies. */
static void collect_groups(void)
{
    int i;
    scan.group_count = 0;
    for (i = 0; i < scan.count; ++i) {
        char name[LUT_GROUP_BYTES];
        int at, slot;
        FM_Lut_copy(name, sizeof name, listing[i].name);
        if (!name[0])
            continue;
        for (at = 0; at < scan.group_count; ++at)
            if (FM_Lut_fold_compare(scan.groups[at], name) == 0)
                break;
        if (at < scan.group_count)
            continue;
        if (scan.group_count >= GROUPS) {
            scan.ignored += 1;
            continue;
        }
        slot = scan.group_count;
        while (slot > 0 && FM_Lut_fold_compare(scan.groups[slot - 1], name) > 0) {
            FM_Lut_copy(scan.groups[slot], LUT_GROUP_BYTES, scan.groups[slot - 1]);
            --slot;
        }
        FM_Lut_copy(scan.groups[slot], LUT_GROUP_BYTES, name);
        scan.group_count += 1;
    }
}

/* The next group folder, or 0 when every folder was scanned. */
static int next_folder(void)
{
    if (scan.group_next >= scan.group_count)
        return 0;
    FM_Lut_copy(scan.group, sizeof scan.group, scan.groups[scan.group_next]);
    scan.group_next += 1;
    FM_Lut_copy(scan.folder, sizeof scan.folder, FOLDER_ROOT);
    strcat(scan.folder, "\\");
    if (strlen(scan.folder) + strlen(scan.group) < sizeof scan.folder)
        strcat(scan.folder, scan.group);
    return 1;
}

static void finish_scan(void)
{
    unsigned int count = FM_LutCatalog_staged();
    FM_LutCatalog_commit(count, 1);
    FM_LOG_TEXT("LUT catalog entries", count);
    if (scan.ignored)
        FM_LOG_TEXT("LUT catalog ignored", (unsigned int)scan.ignored);
    if (scan.overflow)
        FM_LOG_TEXT("LUT catalog over capacity", (unsigned int)scan.overflow);
    if (scan.unknown_modes)
        FM_LOG_TEXT("LUT catalog unknown mode", (unsigned int)scan.unknown_modes);
    if (scan.errors)
        FM_LOG_TEXT("LUT catalog card errors", (unsigned int)scan.errors);
    lut_catalog_published.errors = (unsigned int)scan.errors;
    conversion_refresh = 0;
    enter(SCAN_DONE);
}

static void begin_scan(void)
{
    scan.failures = scan.retry_ticks = 0;
    scan.errors = scan.overflow = scan.ignored = 0;
    scan.unknown_modes = 0;
    scan.root_done = 0;
    scan.group_count = scan.group_next = 0;
    scan.index = scan.count = 0;
    scan.group[0] = 0;
    FM_Lut_copy(scan.folder, sizeof scan.folder, FOLDER_ROOT);
    FM_LutCatalog_begin();
    lut_catalog_published.groups = 0;
    scan.epoch = FM_Cardio_mediaEpoch();
    enter(SCAN_GROUPS_START);
}

static void fail(int status)
{
    (void)status;
    scan.errors += 1;
    scan.failures += 1;
    scan.retry_ticks = RETRY_TICKS;
    enter(SCAN_WAIT);
}

/* A valid marker is written and verified before any other output. Hide the
 * associated final files even when cleanup cannot finish. A fresh listing
 * can clean the rest after the SD card is remounted. */
static int journal_file(int index, const char *suffix, const char *stem)
{
    char *file = listing[index].name;
    const char *dot = strchr(file, '.');
    char entry_stem[9];
    if ((listing[index].attributes & ATTRIBUTE_NON_FILE) || !dot ||
        !FM_Lut_same_text(dot + 1, suffix))
        return 0;
    FM_Lut_stem(entry_stem, sizeof entry_stem, file);
    return !stem || FM_Lut_same_text(entry_stem, stem);
}

static const char *const journal_finals[] = FM_LUT_JOURNAL_FINAL_SUFFIXES;
static const char *const journal_temps[] = FM_LUT_JOURNAL_TEMP_SUFFIXES;

static void hide_journal_files(void)
{
    for (int i = 0; i < scan.count; ++i)
        for (int member = 0; member < scan.journal_files; ++member)
            if (journal_file(i, journal_finals[member], scan.journal_stem) ||
                journal_file(i, journal_temps[member], scan.journal_stem))
                listing[i].attributes |= ATTRIBUTE_NON_FILE;
}

static int journal_cleanup(void)
{
    if (scan.job_started) {
        if (job.state == FM_CARDIO_BUSY)
            return 0;
        scan.job_started = 0;
        if (job.state != FM_CARDIO_DONE)
            scan.journal_failed = 1;
        ++scan.journal_delete;
    }
    int marker = 2 * scan.journal_files;
    while (scan.journal_delete <= marker) {
        int step = scan.journal_delete;
        const char *suffix = step < scan.journal_files ? journal_finals[step] :
            step < marker ? journal_temps[step - scan.journal_files] : FM_LUT_JOURNAL_EXT;
        if (step == marker && scan.journal_failed)
            break;
        int i = 0;
        while (i < scan.count && !journal_file(i, suffix, scan.journal_stem))
            ++i;
        if (i < scan.count) {
            if (FM_Cardio_busy())
                return 0;
            if (FM_Cardio_delete(&job, FM_CardioEpochMedium(scan.epoch), scan.folder, listing[i].name) == 0) {
                scan.job_started = 1;
                return 0;
            }
            scan.journal_failed = 1;
        }
        ++scan.journal_delete;
    }
    hide_journal_files();
    if (scan.journal_failed)
        ++scan.errors;
    return 1;
}

static int journal_members(void)
{
    if (job.state != FM_CARDIO_DONE)
        return 0;
    if (job.length == sizeof(FM_LUT_CONVERT_JOURNAL) - 1 &&
        !memcmp(text, FM_LUT_CONVERT_JOURNAL, sizeof(FM_LUT_CONVERT_JOURNAL) - 1))
        return FM_LUT_JOURNAL_FILES;
    if (job.length == sizeof(FM_LUT_CONVERT_JOURNAL_V1) - 1 &&
        !memcmp(text, FM_LUT_CONVERT_JOURNAL_V1, sizeof(FM_LUT_CONVERT_JOURNAL_V1) - 1))
        return FM_LUT_JOURNAL_V1_FILES;
    return 0;
}

/* ---- stems of the finished listing ---- */

static int same_stem(int index, const char *stem)
{
    char other[9];
    if (listing[index].attributes & ATTRIBUTE_NON_FILE)
        return 0;
    if (FM_Lut_file_kind(listing[index].name) == LUT_FILE_OTHER)
        return 0;
    FM_Lut_stem(other, sizeof other, listing[index].name);
    return FM_Lut_same_text(other, stem);
}

/* The one file that stands for a stem: JSN, JS4, CUB, then a lone companion. */
static int anchor_of(const char *stem)
{
    int i, anchor = -1, rank = 99;
    for (i = 0; i < scan.count; ++i) {
        int kind, order;
        if (!same_stem(i, stem))
            continue;
        kind = FM_Lut_file_kind(listing[i].name);
        order = kind == LUT_FILE_JSN ? 0 : kind == LUT_FILE_JS4 ? 1 : kind == LUT_FILE_CUB ? 2 :
            kind == LUT_FILE_LUT ? 3 : 4;
        if (order < rank) {
            rank = order;
            anchor = i;
        }
    }
    return anchor;
}

static int next_anchor(void)
{
    for (; scan.index < scan.count; ++scan.index) {
        char stem[9];
        if (listing[scan.index].attributes & ATTRIBUTE_NON_FILE)
            continue;
        if (FM_Lut_file_kind(listing[scan.index].name) == LUT_FILE_OTHER)
            continue;
        FM_Lut_stem(stem, sizeof stem, listing[scan.index].name);
        if (!stem[0])
            continue;
        if (anchor_of(stem) == scan.index) {
            scan.index += 1;
            return 1;
        }
    }
    return 0;
}

static void setup_stem(int anchor)
{
    int i;
    FM_Lut_stem(scan.stem, sizeof scan.stem, listing[anchor].name);
    scan.has_jsn = scan.has_lut = scan.has_js4 = scan.has_lu4 = scan.has_cub = 0;
    scan.cub_done = 0;
    scan.jsn_bytes = scan.lut_bytes = scan.js4_bytes = scan.lu4_bytes = scan.cub_bytes = 0;
    scan.bases = scan.broken = 0;
    scan.has_name = scan.has_short = 0;
    scan.name[0] = scan.short_name[0] = scan.description[0] = 0;
    scan.input = LUT_INPUT_UNKNOWN;
    scan.edge = 0;
    scan.jsn_file[0] = scan.lut_file[0] = scan.js4_file[0] = scan.lu4_file[0] = scan.cub_file[0] = 0;
    for (i = 0; i < scan.count; ++i) {
        if (!same_stem(i, scan.stem))
            continue;
        switch (FM_Lut_file_kind(listing[i].name)) {
        case LUT_FILE_JSN:
            scan.has_jsn = 1;
            scan.jsn_bytes = listing[i].bytes;
            FM_Lut_copy(scan.jsn_file, sizeof scan.jsn_file, listing[i].name);
            break;
        case LUT_FILE_LUT:
            scan.has_lut = 1;
            scan.lut_bytes = listing[i].bytes;
            FM_Lut_copy(scan.lut_file, sizeof scan.lut_file, listing[i].name);
            break;
        case LUT_FILE_JS4:
            scan.has_js4 = 1;
            scan.js4_bytes = listing[i].bytes;
            FM_Lut_copy(scan.js4_file, sizeof scan.js4_file, listing[i].name);
            break;
        case LUT_FILE_LU4:
            scan.has_lu4 = 1;
            scan.lu4_bytes = listing[i].bytes;
            FM_Lut_copy(scan.lu4_file, sizeof scan.lu4_file, listing[i].name);
            break;
        case LUT_FILE_CUB:
            scan.has_cub = 1;
            scan.cub_bytes = listing[i].bytes;
            FM_Lut_copy(scan.cub_file, sizeof scan.cub_file, listing[i].name);
            break;
        default:
            break;
        }
    }
}

/* ---- one stem's entry ---- */

static void finalize_stem(const struct FM_LutCube *cube)
{
    struct lut_entry *entry;
    char name[LUT_NAME_BYTES];
    int input;

    if (!scan.has_name && cube && cube->title_set)
        FM_Lut_copy(name, sizeof name, cube->title);
    else if (scan.has_name)
        FM_Lut_copy(name, sizeof name, scan.name);
    else
        FM_Lut_copy(name, sizeof name, scan.stem);
    entry = FM_LutCatalog_stage();
    if (!entry) {
        scan.overflow += 1;
        return;
    }
    memset(entry, 0, sizeof *entry);
    if (scan.group[0]) {
        FM_Lut_copy(entry->path, sizeof entry->path, scan.group);
        strcat(entry->path, "\\");
        if (strlen(entry->path) + strlen(scan.stem) < sizeof entry->path)
            strcat(entry->path, scan.stem);
    } else {
        FM_Lut_copy(entry->path, sizeof entry->path, scan.stem);
    }
    FM_Lut_copy(entry->group, sizeof entry->group, scan.group);
    FM_Lut_copy(entry->name, sizeof entry->name, name);
    if (scan.has_short)
        FM_Lut_copy(entry->short_name, sizeof entry->short_name, scan.short_name);
    else
        FM_Lut_short_from_name(entry->short_name, sizeof entry->short_name, name);
    FM_Lut_copy(entry->description, sizeof entry->description, scan.description);
    entry->input_detected = scan.input;
    input = FM_Lut_inputs_override(entry->path);
    entry->input = (unsigned char)(input > 0 ? input : scan.input);
    entry->edge = scan.edge;
    entry->prepared = (unsigned char)(scan.bases != 0);
    entry->bases = (unsigned char)scan.bases;
    if (scan.broken)
        entry->status = (unsigned char)scan.broken;
    else if (entry->prepared)
        entry->status = LUT_READY;
    else
        entry->status = entry->input ? LUT_NOT_PREPARED : LUT_INPUT_NEEDED;
}

static int want_cube(void)
{
    return scan.has_cub && !scan.cub_done &&
        (!scan.has_name || !scan.edge || scan.input == LUT_INPUT_UNKNOWN);
}

static void after_pairs(void)
{
    if (!scan.bases)
        scan.broken = LUT_BROKEN_UNREADABLE;
    if (want_cube()) {
        enter(SCAN_CUB);
        return;
    }
    finalize_stem(0);
    enter(SCAN_STEMS);
}

static void next_pair(void)
{
    /* A DR400 document may need no companion either, so any .JS4 is read. */
    if (scan.base == LUT_BASE_DR100 && scan.has_js4) {
        scan.base = LUT_BASE_DR400;
        enter(SCAN_JSN);
        return;
    }
    after_pairs();
}

static void pair_failed(void)
{
    next_pair();
}

static void choose_stem(void)
{
    /* Any recipe file is read first: only the document says whether its base
     * needs a companion, and whether a stray one beside it is ignored. */
    if (scan.has_jsn) {
        scan.base = LUT_BASE_DR100;
        enter(SCAN_JSN);
        return;
    }
    if (scan.has_js4) {
        scan.base = LUT_BASE_DR400;
        enter(SCAN_JSN);
        return;
    }
    if (scan.has_lut || scan.has_lu4) {
        scan.broken = LUT_BROKEN_UNREADABLE;   /* a companion without a document */
        if (want_cube()) {
            enter(SCAN_CUB);
            return;
        }
        finalize_stem(0);
        enter(SCAN_STEMS);
        return;
    }
    enter(SCAN_CUB);
}

static const char *current_jsn(void)
{
    return scan.base == LUT_BASE_DR100 ? scan.jsn_file : scan.js4_file;
}

static const char *current_lut(void)
{
    return scan.base == LUT_BASE_DR100 ? scan.lut_file : scan.lu4_file;
}

static void start_blob(void)
{
    unsigned int length = scan.blob_size - scan.blob_offset;
    if (length > READ_BYTES)
        length = READ_BYTES;
    length = round_lines(length);
    if (length > READ_BYTES)
        length = READ_BYTES;
    if (FM_Cardio_readAt(&job, scan.folder, current_lut(), text, (int)length, scan.blob_offset) == 0)
        scan.job_started = 1;
}

/* The JSN of the current pair finished reading. */
static void jsn_done(void)
{
    struct FM_LutJsn jsn;
    int length = job.length, stripped;
    if (job.state != FM_CARDIO_DONE || length <= 0 || length >= READ_BYTES) {
        pair_failed();
        return;
    }
    scan.jsn_crc = x70_crc32(text, (unsigned int)length);
    stripped = FM_LutJsn_read(text, length, &jsn);
    if (stripped < 0) {
        if (jsn.mode == LUT_MODE_UNKNOWN)
            scan.unknown_modes += 1;
        pair_failed();
        return;
    }
    if (!scan.has_name && jsn.has_name) {
        FM_Lut_copy(scan.name, sizeof scan.name, jsn.name);
        scan.has_name = 1;
    }
    if (!scan.has_short && jsn.has_short) {
        FM_Lut_copy(scan.short_name, sizeof scan.short_name, jsn.short_name);
        scan.has_short = 1;
    }
    if (!scan.description[0] && jsn.has_description)
        FM_Lut_copy(scan.description, sizeof scan.description, jsn.description);
    if (scan.input == LUT_INPUT_UNKNOWN && jsn.has_input)
        scan.input = jsn.input;
    if (jsn.mode == LUT_MODE_HARDWARE) {
        /* The document holds the whole recipe: its base is present without a
         * companion, and a .LUT beside it is ignored rather than checked. */
        scan.bases |= scan.base;
        next_pair();
        return;
    }
    scan.blob_size = scan.base == LUT_BASE_DR100 ? scan.lut_bytes : scan.lu4_bytes;
    if (scan.blob_size != LUT_BLOB_BYTES) {
        pair_failed();
        return;
    }
    scan.blob_offset = 0;
    scan.nodes_crc = scan.blob_crc = 0;
    enter(SCAN_BLOB);
}

static void blob_done(void)
{
    int length = job.length;
    unsigned int magic, film_crc, nodes_crc, count;
    if (job.state != FM_CARDIO_DONE || length <= 0) {
        pair_failed();
        return;
    }
    if (!scan.blob_offset) {
        if (length < 16) {
            pair_failed();
            return;
        }
        memcpy(&magic, text, 4);
        memcpy(&film_crc, text + 4, 4);
        memcpy(&nodes_crc, text + 8, 4);
        memcpy(&count, text + 12, 4);
        if (magic != LUT_BLOB_MAGIC || film_crc != scan.jsn_crc || count != LUT_BLOB_NODES) {
            pair_failed();
            return;
        }
        scan.blob_crc = nodes_crc;
        scan.nodes_crc = x70_crc32(text + 16, (unsigned int)length - 16u);
        scan.blob_offset = (unsigned int)length;
    } else {
        scan.nodes_crc = x70_crc32_update(scan.nodes_crc, text, (unsigned int)length);
        scan.blob_offset += (unsigned int)length;
    }
    if (scan.blob_offset < scan.blob_size) {
        enter(SCAN_BLOB);
        return;
    }
    if (scan.nodes_crc != scan.blob_crc) {
        pair_failed();
        return;
    }
    scan.bases |= scan.base;
    next_pair();
}

static void cube_done(void)
{
    struct FM_LutCube cube;
    if (job.state != FM_CARDIO_DONE || job.length <= 0) {
        if (!scan.bases)
            scan.broken = LUT_BROKEN_UNREADABLE;
        finalize_stem(0);
        enter(SCAN_STEMS);
        return;
    }
    FM_LutCube_read(&cube, text, job.length);
    /* A .CUB-only stem reports the file's own reason; a prepared stem keeps
     * its pair result and only takes the missing name, input and edge. */
    if (scan.bases || scan.has_jsn || scan.has_lut || scan.has_js4 || scan.has_lu4) {
        if (scan.input == LUT_INPUT_UNKNOWN)
            scan.input = cube.input;
        if (!scan.edge && !cube.one_d && cube.have_size && cube.size >= 2 && cube.size <= 65)
            scan.edge = (unsigned char)cube.size;
        if (cube.title_set && !scan.has_name) {
            FM_Lut_copy(scan.name, sizeof scan.name, cube.title);
            scan.has_name = 1;
        }
    } else {
        if (cube.one_d)
            scan.broken = LUT_BROKEN_1D;
        else if (!cube.have_size || cube.size < 2)
            scan.broken = LUT_BROKEN_UNREADABLE;
        else if (cube.size > 65)
            scan.broken = LUT_BROKEN_SIZE;
        scan.input = cube.input;
        scan.edge = cube.have_size ? (unsigned char)(cube.size > 255 ? 255 : cube.size) : 0;
        if (cube.title_set) {
            FM_Lut_copy(scan.name, sizeof scan.name, cube.title);
            scan.has_name = 1;
        }
    }
    finalize_stem(0);
    enter(SCAN_STEMS);
}

/* One run of the state machine while no job of ours is in flight. Returns
 * after it starts a card job or has nothing left to do now. */
static void scan_work(void)
{
    for (;;) {
        switch (scan.state) {
        case SCAN_DONE:
            return;
        case SCAN_WAIT:
            if (!FM_Cardio_ready()) {
                FM_LutCatalog_unavailable();
                return;
            }
            if (!rec_idle())
                return;
            /* Power-on: the engine loads the saved LUT first (bounded). */
            if (!scanned_once && scan.ticks < STARTUP_WAIT_TICKS) {
                int loading = 0, answered = 0;
                const struct FM_LutEngineStartupLoadingAsked asked = { &loading, &answered };
                FM_LutEngineStartupLoadingAsked_emit(&asked);
                if (answered && loading)
                    return;
            }
            scanned_once = 1;
            begin_scan();
            break;
        case SCAN_GROUPS_START: {
            int status = FM_Cardio_listFolders(&job, scan.folder, listing, LIST_CAPACITY);
            if (status == FM_CARDIO_UNSUPPORTED) {
                /* This body cannot list folders: the root's files only. */
                enter(SCAN_LIST_START);
                break;
            }
            if (status != 0)
                return;                 /* busy: retried at the next tick */
            enter(SCAN_GROUPS);
            return;
        }
        case SCAN_GROUPS:
            if (job.state == FM_CARDIO_BUSY)
                return;
            if (job.state == FM_CARDIO_DONE) {
                scan.count = job.count;
                collect_groups();
                lut_catalog_published.groups = (unsigned int)scan.group_count;
            } else {
                scan.errors += 1;       /* files only: the groups stay unknown */
            }
            scan.index = scan.count = 0;
            enter(SCAN_LIST_START);
            break;
        case SCAN_LIST_START:
            if (FM_Cardio_listAll(&job, scan.folder, "*.*", listing, LIST_CAPACITY) != 0)
                return;                 /* busy: retried at the next tick */
            enter(SCAN_LIST);
            return;
        case SCAN_LIST:
            if (job.state == FM_CARDIO_BUSY)
                return;
            if (job.state != FM_CARDIO_DONE) {
                if (!scan.root_done) {
                    fail(job.status);
                    return;
                }
                scan.errors += 1;       /* a vanished group does not stall the scan */
                scan.index = scan.count = 0;
                if (!next_folder()) {
                    finish_scan();
                    return;
                }
                enter(SCAN_LIST_START);
                break;
            }
            scan.count = job.count;
            scan.ignored += job.seen - job.count;
            lut_catalog_published.listings += 1;
            lut_catalog_published.listed += (unsigned int)job.seen;
            if (!scan.root_done) {
                scan.root_done = 1;
            } else {
                lut_catalog_published.group_listed += (unsigned int)job.count;
            }
            scan.index = scan.journal_next = 0;
            scan.list_complete = job.seen == job.count;
            enter(SCAN_JOURNAL_NEXT);
            break;
        case SCAN_JOURNAL_NEXT:
            if (scan.journal_next >= scan.count) {
                enter(SCAN_STEMS);
                break;
            }
            scan.journal_index = scan.journal_next++;
            if (journal_file(scan.journal_index, FM_LUT_JOURNAL_EXT, 0))
                enter(SCAN_JOURNAL_READ);
            break;
        case SCAN_JOURNAL_READ:
            if (!scan.job_started) {
                if (FM_Cardio_read(&job, scan.folder, listing[scan.journal_index].name,
                                    text, 64) != 0)
                    return;
                scan.job_started = 1;
                return;
            }
            if (job.state == FM_CARDIO_BUSY)
                return;
            scan.journal_files = journal_members();
            if (scan.journal_files) {
                FM_Lut_stem(scan.journal_stem, sizeof scan.journal_stem, listing[scan.journal_index].name);
                scan.journal_delete = scan.journal_failed = 0;
                if (scan.list_complete) {
                    enter(SCAN_JOURNAL_DELETE);
                    break;
                }
                hide_journal_files();
            } else if (job.state != FM_CARDIO_DONE) {
                scan.journal_files = FM_LUT_JOURNAL_FILES;
                FM_Lut_stem(scan.journal_stem, sizeof scan.journal_stem, listing[scan.journal_index].name);
                hide_journal_files();
                ++scan.errors;
            }
            enter(SCAN_JOURNAL_NEXT);
            break;
        case SCAN_JOURNAL_DELETE:
            if (!journal_cleanup())
                return;
            enter(SCAN_JOURNAL_NEXT);
            break;
        case SCAN_STEMS:
            if (!next_anchor()) {
                scan.index = scan.count = 0;
                if (next_folder()) {
                    enter(SCAN_LIST_START);
                    break;
                }
                finish_scan();
                return;
            }
            setup_stem(scan.index - 1);   /* next_anchor() advanced past it */
            choose_stem();
            if (scan.state == SCAN_STEMS)
                break;                  /* finalized here: next stem */
            return;                     /* a card step is due */
        case SCAN_JSN:
            if (!scan.job_started) {
                if (FM_Cardio_read(&job, scan.folder, current_jsn(), text, READ_BYTES) == 0)
                    scan.job_started = 1;
                return;
            }
            if (job.state == FM_CARDIO_BUSY)
                return;
            scan.job_started = 0;
            jsn_done();
            break;
        case SCAN_BLOB:
            if (!scan.job_started) {
                start_blob();
                return;
            }
            if (job.state == FM_CARDIO_BUSY)
                return;
            scan.job_started = 0;
            blob_done();
            break;
        case SCAN_CUB: {
            unsigned int length;
            if (!scan.job_started) {
                length = scan.cub_bytes < CUB_HEADER_BYTES ? scan.cub_bytes : CUB_HEADER_BYTES;
                if (!length) {
                    scan.broken = scan.bases ? 0 : LUT_BROKEN_UNREADABLE;
                    finalize_stem(0);
                    enter(SCAN_STEMS);
                    break;
                }
                length = round_lines(length);
                if (length > READ_BYTES)
                    length = READ_BYTES;
                if (FM_Cardio_readAt(&job, scan.folder, scan.cub_file, text, (int)length, 0) == 0)
                    scan.job_started = 1;
                return;
            }
            if (job.state == FM_CARDIO_BUSY)
                return;
            scan.job_started = 0;
            cube_done();
            break;
        }
        default:
            enter(SCAN_WAIT);
            return;
        }
    }
}

void FM_LutScan_run(void)
{
    struct lut_scan *s = &scan;
    lut_catalog_published.scan_state = (unsigned int)s->state;
#ifdef XPP_CARDIO_TASK_ISSUE
    /* XPP defers media-task callbacks until the caller polls cardio. */
    if (busy_job())
        (void)FM_Cardio_busy();
#endif
    if (busy_job()) {
        if (++s->busy_ticks > BUSY_LIMIT) {
            FM_Cardio_abandon(&job);
            fail(-1);
        }
        if (busy_job())
            (void)schedule(POLL_MS);
        else
            (void)schedule(TICK_MS);
        return;
    }
    if (__atomic_load_n(&conversion_active, __ATOMIC_ACQUIRE)) {
        (void)schedule(TICK_MS);
        return;
    }
    s->ticks += 1;
    s->busy_ticks = 0;
    if (s->state == SCAN_WAIT && s->retry_ticks > 0) {
        if (--s->retry_ticks > 0) {
            (void)schedule(TICK_MS);
            return;
        }
    }
    /* A card change mid-scan replaces the contents under us: start over. */
    if (s->state != SCAN_WAIT && FM_Cardio_mediaEpoch() != s->epoch) {
        fail(-1);
        return;
    }
    if (s->state == SCAN_DONE && (!FM_Cardio_ready() ||
                                  FM_Cardio_mediaEpoch() != s->epoch)) {
        if (!FM_Cardio_ready())
            FM_LutCatalog_unavailable();
        enter(SCAN_WAIT);
    }
    if (s->reload_request) {
        s->reload_request = 0;
        enter(SCAN_WAIT);
        s->retry_ticks = 0;
    }
    scan_work();
    if (busy_job())
        (void)schedule(POLL_MS);
    else
        (void)schedule(TICK_MS);        /* idle gate, removal and reload */
}
XPP_STOCK_CALLBACK(FM_LutScan_run);

void FM_LutScan_rescan(void)
{
    scan.reload_request = 1;
    if (started)
        (void)schedule(POLL_MS);
}

void FM_LutScan_conversionBegin(void)
{
    __atomic_store_n(&conversion_active, 1, __ATOMIC_RELEASE);
}

void FM_LutScan_conversionEnd(int committed)
{
    if (committed) {
        conversion_refresh = 1;
        scan.reload_request = 1;
    }
    __atomic_store_n(&conversion_active, 0, __ATOMIC_RELEASE);
    if (committed && started)
        (void)schedule(POLL_MS);
}

void FM_LutScan_boot(void)
{
    if (started)
        return;
    started = 1;
    scan.state = SCAN_WAIT;
    scan.retry_ticks = 0;
    (void)schedule(TICK_MS);
}

static void card_changed(void)
{
    scan.reload_request = 1;
    if (started)
        (void)schedule(POLL_MS);
}

FM_ON(FM_CardChanged, card_changed);
