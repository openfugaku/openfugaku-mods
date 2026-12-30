/* Films of the SD card's FUJIMOD\FILMS folder: the loader, and saving and
 * removing one film's file (fm_film_files.h). Loading starts once the SD card
 * is mounted and the camera idles in REC, and fills the camera's film records.
 *
 * Requests and SD card events schedule the runs, which start storage jobs and
 * watch for a stuck one. While a job of this file is in flight, the work runs
 * again after POLL_MS, so a full scan reads its files back to back; otherwise
 * it runs at TICK_MS. A save re-reads only its own file and updates its entry.
 *
 * Files whose names are not NNN*.JSN/.JSO with NNN in 200..215 are ignored; two files with the same
 * number both stay out; a file that fails to parse stays out. The lowest
 * valid IDs load, as many as the camera holds. FM_filmFiles is for tests and USB
 * inspection.
 *
 * The catalog is known only after a listing reached the end of the folder (a
 * missing folder lists as empty). A failed listing leaves it unknown, not
 * empty: no SD card films are published, and the listing is retried every
 * RETRY_TICKS until one succeeds. A save or a removal runs only on a known
 * catalog. Writers allocate IDs only then, and count the files left out as
 * duplicates or unreadable.
 *
 * Built-in films (lib/film-storage records.c) are published at registration,
 * with no SD card, and merged into every completed or failed listing and every
 * refresh of a built-in's number: a file with a built-in's ID that parses to
 * the same film is ignored (the built-in stays), one that differs replaces the
 * built-in, and a duplicate or unreadable one leaves the built-in. IDs stay
 * distinct, so the merged catalog still fits the camera. */
#include <string.h>
#include "fm_event.h"
#include "fm_work.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_cardio_folder.h"
#include "fm_cardio_live_view.h"
#include "fm_cardio_memory.h"
#include "fm_cardio_pace.h"
#include "fm_sd_card_hold.h"
#include "fm_films.h"
#include "fm_film_files.h"
#include "fm_film_loading.h"
#include "fm_film_records.h"

#define FOLDER "FUJIMOD\\FILMS"
#define TICK_MS 300                 /* idle-gate wait and failure retry */
#define POLL_MS 10                  /* next step once a job of this file has finished */
#define WAIT_MS 100                 /* a save or removal waits for the storage queue */
#define WAIT_LIMIT (6000 / WAIT_MS)
#define RETRY_TICKS 10              /* 3 s between attempts after a failure */
#define BUSY_LIMIT (60000 / POLL_MS)

#define LISTED FM_FILM_FILES_LISTED

enum { WAIT, LISTING, READING, READ_FILE, DONE, FAILED, READ_LUT, OPERATION };

struct FM_FilmFilesState FM_filmFiles;

static FM_CARDIO_JOB_MEMORY struct FM_CardioJob job;
static FM_CARDIO_JOB_MEMORY struct FM_CardioEntry entries[LISTED];
static FM_CARDIO_BUFFER_MEMORY char text[FM_FILM_DOCUMENT_BYTES];
static int candidate_ids[LISTED];
static int pending_count;              /* records filled so far */

/* The table of cubes that comes with a film file, on a body that develops with one. */
static const char *lut_name;
static unsigned int lut_film;
static int lut_length, lut_started;
static char adopted_lut[FM_FILM_FILE_NAME];
static bool adopting;                   /* the file read back is another feature's: its table comes after it */

/* One save or removal: its steps are linked only with the call that starts one. */
static void (*operation)(void);
static int operation_phase, operation_waits;
static enum FM_FilmFilesResult operation_result;
static struct FM_SdCardTicket operation_ticket;     /* from the request to its result */
static unsigned int saving_id;
static FM_CardioMedium saving_medium;   /* the SD card the catalog came from */
static char saving_file[FM_FILM_FILE_NAME];
static char saving_source[FM_FILM_FILE_NAME];
static FM_FilmFormat save_format;

static unsigned int stepping, observed_epoch;
static int started;

#if FM_FILM_FILES_SD_CARD
static void run(void);
FM_WORK_DEFINE(film_files_work, run, FM_PHASE_OVERLAYS);

static int schedule(unsigned int ms)
{
    return ms ? FM_Work_scheduleAfter(&film_files_work, ms) : FM_Work_schedule(&film_files_work);
}
#else
/* Nothing starts the loader and its steps are not linked: the built-in films stand alone. */
static int schedule(unsigned int ms) { (void)ms; return 0; }
#endif

static int busy_job(void)
{
    return FM_cardioActive == &job && job.state == FM_CARDIO_BUSY;
}

/* Sort candidates by ID; drop every ID that occurs twice. */
static void choose_candidates(void)
{
    int i, j, n = 0;
    for (i = 0; i < job.count; i++) {
        int id = FM_FilmDocument_id(entries[i].name);
        if (id < 0 || (entries[i].attributes & 0x18))   /* volume labels, folders */
            continue;
        FM_filmFiles.taken |= 1u << (id - FM_FILM_FIRST);
        candidate_ids[n] = i;
        n++;
    }
    for (i = 1; i < n; i++)                             /* insertion sort by ID */
        for (j = i; j > 0 && FM_FilmDocument_id(entries[candidate_ids[j]].name) <
                              FM_FilmDocument_id(entries[candidate_ids[j - 1]].name); j--) {
            int t = candidate_ids[j];
            candidate_ids[j] = candidate_ids[j - 1];
            candidate_ids[j - 1] = t;
        }
    for (i = 0, j = 0; i < n; i++) {
        int id = FM_FilmDocument_id(entries[candidate_ids[i]].name);
        int before = i > 0 && FM_FilmDocument_id(entries[candidate_ids[i - 1]].name) == id;
        int after = i + 1 < n && FM_FilmDocument_id(entries[candidate_ids[i + 1]].name) == id;
        if (before || after) {
            FM_filmFiles.duplicates += 1;
            continue;
        }
        candidate_ids[j++] = candidate_ids[i];
    }
    FM_filmFiles.candidates = j;
}

static const char *find_lut(const char *film, int count)
{
    size_t length = strlen(film);
    char name[FM_FILM_FILE_NAME];
    memcpy(name, film, length - 3);
    memcpy(name + length - 3, "LUT", 4);
    for (int i = 0; i < count; ++i)
        if (!(entries[i].attributes & 0x18) && entries[i].bytes == FM_FilmLut_bytes() &&
            !strcmp(entries[i].name, name))
            return entries[i].name;
    return NULL;
}

static int start_next_read(void)
{
    while (FM_filmFiles.next < FM_filmFiles.candidates && (unsigned int)pending_count < FM_FilmRecords_capacity()) {
        const struct FM_CardioEntry *e = &entries[candidate_ids[FM_filmFiles.next]];
        if (FM_Cardio_read(&job, FOLDER, e->name, text, FM_FILM_DOCUMENT_BYTES) == 0)
            return 1;
        return 0;                                       /* storage busy: retry at the next step */
    }
    return -1;                                          /* nothing left */
}

static void finish_load(void)
{
    FM_Films_setReady(true);
    FM_FilmRecords_finish((unsigned int)pending_count);
    FM_filmFiles.loaded = pending_count;
    FM_filmFiles.reload_in_menu = 0;
    FM_filmFiles.state = DONE;
}

/* The catalog stays unknown (no SD card films published) until a retry lists
 * the folder to its end; the built-in films never depend on it. */
static void fail(int error)
{
    FM_FilmRecords_fail();
    FM_filmFiles.last_error = error;
    FM_filmFiles.failures += 1;
    FM_filmFiles.retry_ticks = RETRY_TICKS;
    FM_filmFiles.state = FAILED;
}

/* The camera slept during the read: the file is not to blame. */
static int interrupted(void)
{
    return job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_INTERRUPTED;
}

/* The next operation may begin as soon as the result is known, so the ticket is closed first. */
static void set_result(enum FM_FilmFilesResult result)
{
    FM_SdCardTicket_close(&operation_ticket);
    operation_result = result;
}

/* The saved file is read back and its record replaced in place. An unreadable
 * or unparsable file leaves the catalog, as a full scan would leave it out. */
static void refreshed(bool good)
{
    adopting = false;
    FM_filmFiles.state = DONE;
    set_result(good ? FM_FILM_FILES_DONE : FM_FILM_FILES_FAILED);
}

static void finish_refresh(void)
{
    struct FM_FilmFilesState *l = &FM_filmFiles;
    int parsed = -1;
    l->refresh_started = 0;
    if (interrupted()) return;                 /* read it again */
    if (job.state != FM_CARDIO_DONE) {
        l->last_error = job.status;
        FM_FilmRecords_remove(saving_id);
    } else {
        parsed = FM_FilmRecords_replace(saving_file, text, job.length);
        if (parsed == -16) return;             /* JSON lock busy elsewhere: read it again */
    }
    if (!(l->taken >> (saving_id - FM_FILM_FIRST) & 1u)) l->seen += FM_FilmLut_bytes() ? 2 : 1;
    l->taken |= 1u << (saving_id - FM_FILM_FIRST);      /* the saved file uses the id */
    if (parsed) {
        l->rejected += 1;
        l->last_rejected_id = (int)saving_id;
    }
    if (adopting && !parsed && FM_FilmLut_bytes()) {
        size_t stem = strlen(saving_file) - 3;
        memcpy(adopted_lut, saving_file, stem);
        memcpy(adopted_lut + stem, "LUT", 4);
        lut_name = adopted_lut;
        lut_film = saving_id;
        lut_length = job.length;
        lut_started = 0;
        l->state = READ_LUT;
        return;
    }
    refreshed(!parsed && (adopting || FM_FilmRecords_readBack()));
}

static void kick(void)
{
    if (started) (void)schedule(0);
}

/* The SD card was changed, or refused: the operation is over. */
static void operation_ends(enum FM_FilmFilesResult result)
{
    FM_filmFiles.state = DONE;
    set_result(result);
}

/* 1 while the storage queue is another's; the operation gives up after WAIT_LIMIT runs. */
static int operation_waits_for_queue(void)
{
    if (!FM_Cardio_busy()) return 0;
    if (FM_SdCardHold_active()) return 1;       /* the hold has its own limit */
    if (++operation_waits >= WAIT_LIMIT) operation_ends(FM_FILM_FILES_BUSY);
    return 1;
}

/* What a start answered: over, or to be asked again. */
static void operation_started(int answer)
{
    if (answer == FM_CARDIO_STARTED) {
        ++operation_phase;
        operation_waits = 0;
    } else if (answer == FM_CARDIO_UNSUPPORTED) {
        operation_ends(FM_FILM_FILES_FAILED);
    } else if (++operation_waits >= WAIT_LIMIT) {
        operation_ends(FM_FILM_FILES_BUSY);
    }
}

static bool operation_may_begin(void)
{
    return FM_FilmFiles_ready() && operation_result != FM_FILM_FILES_WORKING;
}

/* false: the SD card is being closed. */
static bool operation_begins(void (*steps)(void), int phase, int id, const char *file)
{
    operation = steps;
    operation_phase = phase;
    operation_waits = 0;
    operation_result = FM_FILM_FILES_WORKING;
    if (!FM_SdCardTicket_open(&operation_ticket)) {
        operation_result = FM_FILM_FILES_FAILED;
        return false;
    }
    saving_id = (unsigned int)id;
    saving_medium = FM_CardioEpochMedium(FM_filmFiles.epoch);
    strcpy(saving_file, file);
    FM_filmFiles.state = OPERATION;
    return true;
}

/* ---- save: read the file the film was opened from, format over it, write, read back ---- */

enum { SAVE_SOURCE, SAVE_SOURCE_READ, SAVE_FORMAT, SAVE_DOCUMENT, SAVE_DOCUMENT_WRITTEN };

static void save_step(void)
{
    static int length;
    if (operation_phase == SAVE_SOURCE_READ && interrupted()) operation_phase = SAVE_SOURCE;
    if (operation_phase == SAVE_SOURCE_READ || operation_phase == SAVE_DOCUMENT_WRITTEN) {
        if (job.state != FM_CARDIO_DONE) {
            FM_filmFiles.last_error = job.status;
            operation_ends(FM_FILM_FILES_FAILED);
            return;
        }
        if (operation_phase == SAVE_DOCUMENT_WRITTEN) {
            FM_filmFiles.refresh_started = 0;
            FM_filmFiles.state = READ_FILE;
            return;
        }
        operation_phase = SAVE_FORMAT;
    }
    if (operation_phase == SAVE_FORMAT) {
        length = FM_FilmRecords_format(save_format, saving_source[0] ? text : NULL, text, FM_FILM_DOCUMENT_BYTES);
        if (length == -16) return;             /* JSON lock busy elsewhere */
        if (length < 0) {
            operation_ends(FM_FILM_FILES_FAILED);
            return;
        }
        operation_phase = SAVE_DOCUMENT;
    }
    if (operation_waits_for_queue()) return;
    operation_started(operation_phase == SAVE_SOURCE ?
        FM_Cardio_read(&job, FOLDER, saving_source, text, FM_FILM_DOCUMENT_BYTES) :
        FM_Cardio_write(&job, saving_medium, FOLDER, saving_file, text, length));
}

enum FM_FilmFilesResult FM_FilmFiles_save(const struct film_user *film, const char *source, FM_FilmFormat format)
{
    char file[FM_FILM_FILE_NAME];
    if (strlen(source) >= sizeof saving_source) return FM_FILM_FILES_FAILED;
    if (!operation_may_begin()) return FM_FILM_FILES_BUSY;
    int id = FM_FilmRecords_hold(film, file);
    if (id < 0) return FM_FILM_FILES_FAILED;
    strcpy(saving_source, source);
    save_format = format;
    if (!operation_begins(save_step, source[0] ? SAVE_SOURCE : SAVE_FORMAT, id, file)) return FM_FILM_FILES_FAILED;
    kick();
    return FM_FILM_FILES_WORKING;
}

/* ---- a film another feature wrote ---- */

enum FM_FilmFilesResult FM_FilmFiles_adopt(const char *file)
{
    int id = FM_FilmDocument_id(file);
    if (id < 0 || strlen(file) >= FM_FILM_FILE_NAME) return FM_FILM_FILES_FAILED;
    if (!operation_may_begin()) return FM_FILM_FILES_BUSY;
    if (!operation_begins(NULL, 0, id, file)) return FM_FILM_FILES_FAILED;
    adopting = true;
    FM_filmFiles.refresh_started = 0;
    FM_filmFiles.state = READ_FILE;
    kick();
    return FM_FILM_FILES_WORKING;
}

/* ---- remove ---- */

enum { REMOVE_FILE, REMOVED };

static void remove_step(void)
{
    if (operation_phase == REMOVE_FILE) {
        if (!operation_waits_for_queue()) operation_started(FM_Cardio_delete(&job, saving_medium, FOLDER, saving_file));
        return;
    }
    if (job.state != FM_CARDIO_DONE) {
        FM_filmFiles.last_error = job.status;
        operation_ends(FM_FILM_FILES_FAILED);
        return;
    }
    FM_filmFiles.taken &= ~(1u << (saving_id - FM_FILM_FIRST));
    FM_FilmRecords_remove(saving_id);
    operation_ends(FM_FILM_FILES_DONE);
}

enum FM_FilmFilesResult FM_FilmFiles_remove(unsigned int id)
{
    char file[FM_FILM_FILE_NAME];
    if (!operation_may_begin()) return FM_FILM_FILES_BUSY;
    if (FM_FilmRecords_holdLoaded(id, file) < 0) return FM_FILM_FILES_FAILED;
    if (!operation_begins(remove_step, REMOVE_FILE, (int)id, file)) return FM_FILM_FILES_FAILED;
    kick();
    return FM_FILM_FILES_WORKING;
}

enum FM_FilmFilesResult FM_FilmFiles_result(void) { return operation_result; }

/* 1 once a listing of the whole folder has loaded the films from the SD card
 * in the slot (no removal since), with nothing pending. */
bool FM_FilmFiles_ready(void)
{
    return !FM_FilmPicker_publishing() && FM_filmFiles.state == DONE && !FM_filmFiles.reload_request &&
        FM_filmFiles.epoch == FM_Cardio_mediaEpoch();
}

bool FM_FilmFiles_pending(void)
{
    return FM_filmFiles.reload_request || (FM_filmFiles.state != DONE && FM_filmFiles.state != FAILED);
}

void FM_FilmFiles_setCovered(bool covered)
{
    FM_filmFiles.covered = covered;
    if (covered) kick();
}

void FM_FilmFiles_reload(void)
{
    FM_filmFiles.reload_in_menu = 1;
    FM_filmFiles.reload_request = 1;
    kick();
}

#if FM_FILM_FILES_SD_CARD
/* ---- the loader ---- */

static void step(void)
{
    struct FM_FilmFilesState *l = &FM_filmFiles;
    unsigned int epoch;

    if (busy_job())
        return;
    /* Before the SD card closes only a requested save or removal goes on; a scan ends after its file. */
    if (FM_SdCardHold_active() && operation_result != FM_FILM_FILES_WORKING)
        return;
    epoch = FM_Cardio_mediaEpoch();
    if (epoch != observed_epoch) {
        observed_epoch = epoch;
        FM_FilmPicker_sdCardChanged();
    }
    if (FM_FilmPicker_publishing())
        return;
    /* A change of SD card: a listing or read in progress may mix two, so it
     * fails and is retried; a loaded catalog belongs to the removed one. */
    if (l->state != WAIT && l->state != FAILED && epoch != l->epoch) {
        l->refresh_started = 0;
        adopting = false;
        if (operation_result == FM_FILM_FILES_WORKING) set_result(FM_FILM_FILES_FAILED);
        if (l->state == DONE || l->state == OPERATION) {
            l->state = WAIT;
            FM_Films_setReady(false);
        }
        else { fail(FM_CARDIO_WRITES_REFUSED); return; }
    }
    if (l->state == OPERATION) {
        operation();
        return;
    }
    if (l->state == DONE || l->state == FAILED) {
        if (!l->reload_request) return;
        l->reload_request = 0;
        l->state = WAIT;
    }
    if (l->state == WAIT) {
        if (!FM_Cardio_ready() || !(l->covered || FM_Cardio_liveViewIdle(l->reload_in_menu)) || FM_Cardio_busy())
            return;
        if (!FM_FilmLut_clear())
            return;
        l->seen = l->candidates = l->next = l->loaded = l->duplicates = l->rejected = 0;
        l->taken = 0;
        pending_count = 0;
        FM_FilmRecords_begin();
        l->epoch = FM_Cardio_mediaEpoch();
        if (FM_Cardio_list(&job, FOLDER, "*.*", entries, LISTED) == 0)
            l->state = LISTING;
        return;
    }
    if (l->state == READ_FILE) {
        if (!l->refresh_started) {
            if (FM_Cardio_ready() && !FM_Cardio_busy() &&
                FM_Cardio_read(&job, FOLDER, saving_file, text, FM_FILM_DOCUMENT_BYTES) == 0)
                l->refresh_started = 1;
            return;
        }
        if (!FM_FilmLut_forget(saving_id))
            return;
        finish_refresh();
        return;
    }
    if (l->state == LISTING) {
        if (job.state != FM_CARDIO_DONE && job.status != FM_CARDIO_MISSING) {   /* no folder: no films */
            fail(job.status);
            return;
        }
        l->seen = job.seen;
        l->listed = job.count;
        choose_candidates();
        l->state = READING;
        if (start_next_read() < 0)
            finish_load();
        return;
    }
    if (l->state == READ_LUT) {
        if (!lut_started) {
            if (!(adopting || l->covered || FM_Cardio_liveViewIdle(l->reload_in_menu)) || FM_Cardio_busy())
                return;
            int status = FM_FilmLut_start(&job, FOLDER, lut_name);
            if (status >= 0) {
                lut_started = status;
                return;
            }
        } else if (!FM_FilmLut_finish(&job, lut_film, text, (unsigned int)lut_length)) {
            return;
        }
        job.op = 0;
        if (adopting) {
            refreshed(true);
            return;
        }
        l->state = READING;
    }
    if (l->state == READING) {
        if (interrupted()) job.op = 0;                   /* the same file again */
        if (FM_cardioActive == 0 && job.op == FM_CARDIO_READ && job.state != FM_CARDIO_BUSY &&
            l->next < l->candidates) {
            const struct FM_CardioEntry *e = &entries[candidate_ids[l->next]];
            if (job.state == FM_CARDIO_DONE) {
                int id = FM_FilmDocument_id(e->name);
                int parsed = FM_FilmRecords_fill((unsigned int)pending_count, e->name, text, job.length);
                if (parsed == -16)
                    return;                    /* JSON lock busy elsewhere: retry this file */
                if (parsed == 0) {
                    pending_count += 1;
                    lut_name = find_lut(e->name, l->listed);
                    if (lut_name) {
                        lut_film = (unsigned int)id;
                        lut_length = job.length;
                        lut_started = 0;
                        l->state = READ_LUT;
                    }
                } else {
                    l->rejected += 1;
                    l->last_rejected_id = id;
                }
            } else {
                l->rejected += 1;
                l->last_error = job.status;
            }
            l->next += 1;
            job.op = 0;                                  /* consumed */
            if (l->state == READ_LUT)
                return;
        }
        if (job.op == 0 || job.state != FM_CARDIO_BUSY) {
            if (start_next_read() < 0)
                finish_load();
        }
    }
}

/* Runs remain while a scan, an operation or a retry is under way, the loader
 * waits for idle REC, a job is in flight, or a reload was requested. */
static int working(void)
{
    struct FM_FilmFilesState *l = &FM_filmFiles;
    if (!started) return 0;
    if (FM_FilmPicker_watching() || l->reload_request) return 1;
    /* Without an SD card a waiting loader sleeps until FM_CardChanged. */
    return l->state == WAIT ? FM_Cardio_ready() : l->state != DONE;
}

static void again(void)
{
    if (busy_job()) (void)schedule(POLL_MS);
    else if (working()) (void)schedule(operation_result != FM_FILM_FILES_WORKING ? TICK_MS :
                                       FM_SdCardHold_active() ? POLL_MS : WAIT_MS);
}

static void run_step(void)
{
    struct FM_FilmFilesState *l = &FM_filmFiles;
    /* Asking advances the queue on a camera whose storage task only posts its answers. */
    if (busy_job()) (void)FM_Cardio_busy();
    if (busy_job()) {
        if (++l->busy_ticks > BUSY_LIMIT) {             /* about a minute without a callback */
            FM_Cardio_abandon(&job);
            if (operation_result == FM_FILM_FILES_WORKING) set_result(FM_FILM_FILES_FAILED);
            fail(-1);
        }
        return;
    }
    l->ticks += 1;
    l->busy_ticks = 0;
    if (l->state == FAILED && !l->reload_request) {
        if (--l->retry_ticks > 0) return;
        l->state = WAIT;
    }
    step();
}

/* The boot pump and the work run on different tasks: one steps at a time. */
static void run(void)
{
    if (!__sync_bool_compare_and_swap(&stepping, 0, 1)) {
        (void)schedule(POLL_MS);
        return;
    }
    run_step();
    again();
    __sync_lock_release(&stepping);
}

/* Boot pacing (lib/cardio/pace): while the first catalog of this power on
 * loads, the pump runs a step between its polls, never while the job is busy
 * (step() checks too). A failed listing waits for its retry at the tick. */
static int booting(void)
{
    return FM_filmFiles.state == WAIT || FM_filmFiles.state == LISTING || FM_filmFiles.state == READING;
}

static void pace_step(void)
{
    if (!__sync_bool_compare_and_swap(&stepping, 0, 1)) return;
    step();
    __sync_lock_release(&stepping);
}
static struct FM_CardioPacer pacer = { booting, pace_step, 1, 0 };
static FM_CARDIO_JOB_MEMORY struct FM_CardioFolder film_files = {.folder = FOLDER, .pattern = "*.*"};

static void read_films_again(struct FM_CardioFolder *folder)
{
    (void)folder;
    if (FM_filmFiles.state == WAIT) return;             /* nothing read yet */
    FM_filmFiles.reload_request = 1;
    kick();
}

static void start(void)
{
    if (started) return;
    started = 1;
    FM_Cardio_watchFolder(&film_files, read_films_again);
    FM_filmFiles.state = WAIT;
    FM_Films_setReady(false);
    if (schedule(0) >= 0)
        (void)FM_CardioPace_register(&pacer);
}
FM_ON(FM_BootScreenOn, start);

static void sd_card_closing(void)
{
    if (operation_ticket.open) (void)schedule(0);
}
FM_ON(FM_SdCardClosing, sd_card_closing);

static void job_completed(const struct FM_CardJobCompleted *event)
{
    (void)event;
    kick();
}
FM_ON(FM_CardJobCompleted, job_completed);

static void sd_card_changed(void)
{
    FM_FilmPicker_sdCardChanged();
    kick();
}
FM_ON(FM_CardChanged, sd_card_changed);
#endif
