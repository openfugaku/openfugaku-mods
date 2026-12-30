/* SAVE LOG of the DIAGNOSTICS page (xp5_diagnostics.h): OK on the row
 * takes a snapshot of the shared event ring (lib/log) through FM_Log_copy
 * and the page's facts as text into fixed buffers of the image. Two
 * whole-file writes are queued later through lib/cardio, whose worker
 * hands them to stock's storage task, each replacing the file before it:
 * - FUJIMOD\XE5LOG.BIN: the snapshot's records as FM_Log_copy gave them,
 *   40 bytes each, oldest first. `lib/log/decode.py XE5LOG.BIN` prints it.
 * - FUJIMOD\XE5LOG.TXT: the X-E5's own facts, which the ring has no
 *   source for, and the snapshot's newest records as lines (ASCII, CRLF).
 *
 * Where what runs:
 * - OK on the row (stock's UI task): the snapshot and the text are taken
 *   and a one-shot timer of lib/lifetime started. The card is not touched.
 * - The timer's callback (lib/lifetime's timer thread, never the UI task)
 *   looks every FOCALIZED_XP5_LOG_LOOK_MS: the app closed, stock's shooting
 *   display at rest (screen state 9, the UI loop not waiting: what
 *   lib/settings writes under on this body) and no card job of lib/cardio
 *   in flight. When every look for FOCALIZED_XP5_LOG_QUIET_MS found that,
 *   it queues a file's write and then only reads the job's state until it
 *   ends. The second file waits for the same rest again.
 * - Nothing runs before a request, and nothing after the files are written.
 *
 * What it cannot see: this body has no word that says stock is writing. The screen state leaves 9
 * while a still is taken, so a shot restarts the wait, but a burst that is
 * still going to the card with the display back at rest is invisible. The
 * request is the user's: do not ask for it while the access lamp is lit.
 * A write queued then waits behind stock's frames on the storage task.
 *
 * On a camera: the wait for rest and the write of XE5LOG.TXT through
 * lib/cardio ran on an X-E5 on 2026-12-13, with the text then taken from a
 * ring of this mod's own. The snapshot from lib/log, XE5LOG.BIN and the
 * second write have run only in the emulator. */
#include <stdint.h>
#include "fm_action_declare.h"
#include "fm_build_identity.h"
#include "fm_log.h"
#include "fm_mod_declarations.h"
#include "fm_stock_diagnostics.h"
#include "fm_tasks.h"
#include "fm_focal_host.h"
#include "session_log.h"
#include "session.h"
#include "session_internal.h"
#include "stock_watch.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "xp5_diagnostics.h"
#include "xp5_text.h"
#include "xp5_timing.h"

/* The shooting display at rest, the one state lib/settings' idle gate
 * accepts on this body (settings_idle_statuses in the target). */
enum { SCREEN_REST = 9 };

struct Focalized_Xp5SaveLog Focalized_xp5SaveLog;

X70_SHARED static struct FM_CardioJob job;
/* The text, which stock's storage task reads: zeroed storage of the image,
 * not part of the bundle file. */
X70_SHARED static char text[FOCALIZED_XP5_LOG_BYTES];
/* The snapshot, read by the same task. */
X70_SHARED static struct FM_LogRecord records[FOCALIZED_XP5_LOG_RECORDS];
static struct x70_timer timer;
static unsigned int text_bytes;

const char *Focalized_xp5GuardName(uint32_t state);

/* ---- The text -------------------------------------------------------------- */

static void line(struct Focalized_Xp5Text *out, const char *label)
{
    Focalized_xp5TextPut(out, "\r\n");
    Focalized_xp5TextPut(out, label);
    Focalized_xp5TextPut(out, ": ");
}

static void word(struct Focalized_Xp5Text *out, const char *label, uint32_t value)
{
    Focalized_xp5TextPut(out, " ");
    Focalized_xp5TextPut(out, label);
    Focalized_xp5TextPut(out, " ");
    Focalized_xp5TextNumber(out, value);
}

/* A record as a line: its sequence number, the kernel's tick count, and
 * the session's events by name; any other event of the ring as its number
 * in lib/log/include/events.def and its three words. */
static void put_record(struct Focalized_Xp5Text *out, const struct FM_LogRecord *record)
{
    Focalized_xp5TextPut(out, "\r\n");
    Focalized_xp5TextNumber(out, record->sequence);
    Focalized_xp5TextPut(out, " ");
    Focalized_xp5TextNumber(out, record->ticks);
    switch (record->event) {
    case Focalized_Key:
        Focalized_xp5TextPut(out, " KEY ");
        Focalized_xp5TextHex(out, record->subject);
        Focalized_xp5TextPut(out, record->argument1 & 1u ? " UP" : " DOWN");
        return;
    case Focalized_Phase:
        Focalized_xp5TextPut(out, " PHASE ");
        break;
    case Focalized_Guard:
        Focalized_xp5TextPut(out, " GUARD ");
        break;
    case Focalized_Output:
        Focalized_xp5TextPut(out, " OUTPUT ");
        break;
    default:
        Focalized_xp5TextPut(out, " EVENT ");
        Focalized_xp5TextNumber(out, record->event);
        Focalized_xp5TextPut(out, " ");
        Focalized_xp5TextHex(out, record->subject);
        Focalized_xp5TextPut(out, " ");
        Focalized_xp5TextHex(out, record->argument0);
        Focalized_xp5TextPut(out, " ");
        Focalized_xp5TextHex(out, record->argument1);
        return;
    }
    Focalized_xp5TextNumber(out, record->argument1);
    Focalized_xp5TextPut(out, " > ");
    Focalized_xp5TextNumber(out, record->argument0);
    if (record->event == Focalized_Phase) word(out, "CAUSE", record->subject);
}

const void *Focalized_xp5LogRecords(unsigned int *count)
{
    *count = Focalized_xp5SaveLog.records;
    return records;
}

unsigned int Focalized_xp5LogText(char *out, unsigned int capacity)
{
    const struct Focalized_Xp5Diag *diag = &Focalized_xp5Diag;
    const struct Focalized_Xp5StockWatch *watch = &Focalized_xp5StockWatch;
    const struct FM_LogCapabilities *ring = FM_Log_capabilities();
    const unsigned int count = Focalized_xp5SaveLog.records;
    struct FM_StockDiagnosticsLoader loader = {0, 0, 0, 0, 0, 0, 0};
    struct FM_StockDiagnosticsRetreat retreat = {0, 0, 0, 0, 0, 0, 0};
    struct Focalized_Xp5Text at = Focalized_xp5TextInto(out, capacity);
    unsigned int index;

    Focalized_xp5DiagRefresh();
    (void)FM_StockDiagnostics_loader(&loader);
    (void)FM_StockDiagnostics_retreat(&retreat);
    Focalized_xp5TextPut(&at, "FOCALIZED UI X-E5 LOG");
    line(&at, "BUILD");
    Focalized_xp5TextPut(&at, FM_BuildIdentity_commit);
    line(&at, "TIME MS");
    Focalized_xp5TextNumber(&at, diag->refreshed_ms);
    word(&at, "START", diag->start_ms);
    word(&at, "PHASE", (uint32_t)Focalized_sessionPhase);
    line(&at, "LOADER");
    Focalized_xp5TextNumber(&at, diag->loader[0]);
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, diag->loader[1]);
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, diag->loader[2]);
    word(&at, "HELD", loader.held);
    word(&at, "HELD TICK", loader.held_tick);
    word(&at, "OPEN TICK", loader.open_tick);
    word(&at, "READ TICK", loader.read_tick);
    line(&at, "PAGES");
    Focalized_xp5TextPut(&at, "NOW");
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, diag->pages_now);
    word(&at, "PEAK", diag->pages_peak);
    word(&at, "FIRST", diag->first_page);
    word(&at, "SOFT", diag->soft);
    word(&at, "HARD", diag->hard);
    word(&at, "STEP", diag->max_step);
    line(&at, "GUARD");
    Focalized_xp5TextPut(&at, Focalized_xp5GuardName(diag->guard_state));
    word(&at, "POLLS", diag->polls);
    word(&at, "DRAINS", diag->drains);
    word(&at, "FORCED", diag->forced);
    word(&at, "START COUNT", retreat.start_count);
    word(&at, "START TICK", retreat.start_tick);
    word(&at, "DONE COUNT", retreat.done_count);
    word(&at, "DONE TICK", retreat.done_tick);
    line(&at, "UI STACK");
    Focalized_xp5TextNumber(&at, diag->ui_stack_used);
    word(&at, "OF", diag->ui_stack_bytes);
    word(&at, "TASK", diag->ui_task);
    line(&at, "UILIB STACK");
    Focalized_xp5TextNumber(&at, diag->update_stack_used);
    word(&at, "OF", diag->update_stack_bytes);
    word(&at, "TASK", diag->update_task);
    line(&at, "STORAGE");
    Focalized_xp5TextPut(&at, "USED");
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, diag->storage_used);
    word(&at, "PEAK", diag->storage_peak);
    word(&at, "OF", diag->storage_bytes);
    line(&at, "WATCH");
    Focalized_xp5TextPut(&at, "ALL");
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, watch->all);
    word(&at, "OPEN", watch->messages);
    word(&at, "LEFT", watch->left);
    word(&at, "RESTS", watch->rests);
    word(&at, "FULL", watch->full);
    word(&at, "READS", watch->reads);
    word(&at, "SKIPPED", watch->skipped);
    line(&at, "FULL READS");
    Focalized_xp5TextPut(&at, "OPENED");
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, watch->opened);
    word(&at, "STATE", watch->state);
    word(&at, "TIMER", watch->timer);
    word(&at, "REVISION", watch->revision);
    line(&at, "OUTPUT");
    Focalized_xp5TextNumber(&at, diag->output);
    word(&at, "CANVAS", diag->canvas_width);
    Focalized_xp5TextPut(&at, " ");
    Focalized_xp5TextNumber(&at, diag->canvas_height);
    /* Key-to-frame times (xp5_timing.h), before the ring's lines, which
     * take what room is left. */
    Focalized_xp5TimingLog(&at);

    Focalized_xp5TextPut(&at, "\r\n[EVENT LOG]");
    line(&at, "RECORDS");
    Focalized_xp5TextNumber(&at, count);
    word(&at, "RING", ring ? ring->capacity : 0u);
    Focalized_xp5TextPut(&at, " IN XE5LOG.BIN");
    line(&at, "NEWEST");
    Focalized_xp5TextPut(&at, "SEQUENCE TICKS EVENT");
    for (index = count > FOCALIZED_XP5_LOG_LINES ? count - FOCALIZED_XP5_LOG_LINES : 0u; index < count;
         ++index)
        put_record(&at, &records[index]);
    Focalized_xp5TextPut(&at, "\r\nEND\r\n");
    return (unsigned int)(at.at - out);
}

/* ---- The write ------------------------------------------------------------- */

static void look_timer(void);

static FM_CardioMedium save_medium; /* the SD card at the press: both files go to it */

static void look_again(unsigned int ms)
{
    (void)x70_timer_start(&timer, X70_TIMER_ONESHOT, ms, look_timer);
}

static int at_rest(void)
{
    struct FM_StockDiagnosticsUi ui = {0, 0};
    return Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED && FM_StockDiagnostics_ui(&ui) &&
        ui.screen == SCREEN_REST && !ui.waiting;
}

void Focalized_xp5SaveLogLook(void)
{
    struct Focalized_Xp5SaveLog *save = &Focalized_xp5SaveLog;
    struct FM_TaskRunning running = {0};
    uint32_t now;
    ++save->looks;
    if (save->state == FOCALIZED_XP5_LOG_WRITING) {
        if (job.state == FM_CARDIO_DONE && !save->step) {
            /* The records are on the card: the text waits for rest anew. */
            save->step = 1;
            save->quiet_since = 0;
            save->looks_left = FOCALIZED_XP5_LOG_LOOKS;
            save->state = FOCALIZED_XP5_LOG_QUEUED;
            look_again(FOCALIZED_XP5_LOG_LOOK_MS);
        } else if (job.state == FM_CARDIO_DONE) {
            save->state = FOCALIZED_XP5_LOG_SAVED;
        } else if (job.state == FM_CARDIO_FAILED) {
            save->code = job.status;
            save->state = FOCALIZED_XP5_LOG_FAILED;
        } else {
            look_again(FOCALIZED_XP5_LOG_LOOK_MS);
        }
        return;
    }
    if (save->state != FOCALIZED_XP5_LOG_QUEUED) return;
    now = FM_FocalHost_timestampMs();
    if (!at_rest()) {
        save->quiet_since = 0;
    } else if (!save->quiet_since) {
        save->quiet_since = now ? now : 1u;
    }
    if (!save->quiet_since || now - save->quiet_since < FOCALIZED_XP5_LOG_QUIET_MS ||
        FM_Cardio_busy()) {
        ++save->waits;
        if (!save->looks_left || !--save->looks_left) {
            /* Not at rest for a minute: give the request up. */
            save->code = FOCALIZED_XP5_LOG_NO_REST;
            save->state = FOCALIZED_XP5_LOG_FAILED;
            return;
        }
        look_again(FOCALIZED_XP5_LOG_LOOK_MS);
        return;
    }
    ++save->starts;
    save->write_task = FM_Tasks_current(&running) ? (uint32_t)running.task : 0u;
    if (save->step ? FM_Cardio_write(&job, save_medium, "FUJIMOD", "XE5LOG.TXT", text, (int)text_bytes)
                   : FM_Cardio_write(&job, save_medium, "FUJIMOD", "XE5LOG.BIN", (char *)records,
                                      (int)(save->records * sizeof records[0]))) {
        save->code = -2;
        save->state = FOCALIZED_XP5_LOG_FAILED;
        return;
    }
    save->state = FOCALIZED_XP5_LOG_WRITING;
    look_again(FOCALIZED_XP5_LOG_LOOK_MS);
}

static void look_timer(void) { Focalized_xp5SaveLogLook(); }

/* OK on SAVE LOG, on stock's UI task with the app open. The card worker is
 * made here if it is not yet (the X-E5's allocator accepts only stock
 * tasks; lib/settings' start made it at the first display update). */
static void save_run(uint32_t item)
{
    struct Focalized_Xp5SaveLog *save = &Focalized_xp5SaveLog;
    (void)item;
    if (save->state == FOCALIZED_XP5_LOG_QUEUED || save->state == FOCALIZED_XP5_LOG_WRITING) return;
    ++save->requests;
    save->code = 0;
    save->quiet_since = 0;
    if (FM_Cardio_prepare()) {
        save->code = -1;
        save->state = FOCALIZED_XP5_LOG_FAILED;
        return;
    }
    save_medium = FM_CardioCurrentMedium();
    /* The ring as it is at this press, the press among its last records. */
    save->records = Focalized_logSnapshot(records, FOCALIZED_XP5_LOG_RECORDS);
    text_bytes = Focalized_xp5LogText(text, sizeof text);
    save->bytes = text_bytes + save->records * (unsigned int)sizeof records[0];
    /* A ring that gave no record leaves only the text to write. */
    save->step = save->records ? 0u : 1u;
    save->state = FOCALIZED_XP5_LOG_QUEUED;
    save->looks_left = FOCALIZED_XP5_LOG_LOOKS;
    look_again(FOCALIZED_XP5_LOG_LOOK_MS);
}

static int save_enabled(uint32_t item)
{
    (void)item;
    return Focalized_xp5SaveLog.state != FOCALIZED_XP5_LOG_QUEUED &&
        Focalized_xp5SaveLog.state != FOCALIZED_XP5_LOG_WRITING;
}

FM_ACTION(focalized_save_log, .label = "SAVE LOG", .run = save_run, .enabled = save_enabled);

/* The row's text: what became of the last request. */
void Focalized_xp5SaveLogText(struct FM_Text *out)
{
    const struct Focalized_Xp5SaveLog *save = &Focalized_xp5SaveLog;
    struct Focalized_Xp5Text row;
    out->resource = 0;
    row = Focalized_xp5TextInto(out->utf8, sizeof out->utf8);
    switch (save->state) {
    case FOCALIZED_XP5_LOG_QUEUED:
        Focalized_xp5TextPut(&row, "CLOSE THE MENU");
        break;
    case FOCALIZED_XP5_LOG_WRITING:
        Focalized_xp5TextPut(&row, "WRITING");
        break;
    case FOCALIZED_XP5_LOG_SAVED:
        Focalized_xp5TextPut(&row, "SAVED ");
        Focalized_xp5TextNumber(&row, save->bytes);
        Focalized_xp5TextPut(&row, " B");
        break;
    case FOCALIZED_XP5_LOG_FAILED:
        if (save->code == FOCALIZED_XP5_LOG_NO_REST) {
            Focalized_xp5TextPut(&row, "CAMERA BUSY, NOT SAVED");
            break;
        }
        Focalized_xp5TextPut(&row, "FAILED ");
        Focalized_xp5TextSigned(&row, save->code);
        break;
    default:
        break;
    }
}
