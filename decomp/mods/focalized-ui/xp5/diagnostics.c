/* The DIAGNOSTICS page's facts and rows (xp5_diagnostics.h). Everything
 * here only reads: the SD card loader's words and the tasks' records
 * through lib/stock-diagnostics, the runtime's storage counts, the watch's
 * counters and the display stock composes for. The file names no address.
 *
 * The rows are INFO rows of a declared page: the menu asks a row's text
 * when it reads the page, and the text is written from the facts of the
 * last refresh, which the first row asked after a second reads again.
 *
 * The EVENT LOG page shows records of the shared event ring (lib/log),
 * read through FM_Log_copy; the ring and its records are not this file's.
 *
 * On a camera: both pages were open on an X-E5 on 2026-12-13, when SAVE
 * LOG ran from the EVENT LOG page, which then showed a ring of this mod's
 * own. The rows as they are now, read from lib/log, have run only in the
 * emulator. */
#include <stdint.h>
#include "fm_action_declare.h"
#include "fm_log.h"
#include "fm_menu_declare.h"
#include "fm_stock_diagnostics.h"
#include "fm_stock_display_image.h"
#include "fm_tasks.h"
#include "fm_focal_host.h"
#include "fm_focal_host_storage.h"
#include "session_log.h"
#include "stock_watch.h"
#include "xp5_diagnostics.h"
#include "xp5_renderer.h"
#include "xp5_text.h"
#include "xp5_timing.h"

enum { REFRESH_MS = 1000 };

struct Focalized_Xp5Diag Focalized_xp5Diag;

/* The two stacks' places, kept once the tasks' records gave them: reading
 * how deep one was used is then a walk of its memory. */
static struct FM_StockDiagnosticsStack ui_stack, update_stack;

static uint32_t running_task(void)
{
    struct FM_TaskRunning running = {0};
    return FM_Tasks_current(&running) ? (uint32_t)running.task : 0u;
}

/* A task's record names the task's own stack unless a mod lends the task
 * another for a call (the runtime does, for its steps): asked again until
 * it does. */
static void find_stack(uint32_t task, struct FM_StockDiagnosticsStack *stack)
{
    struct FM_StockDiagnosticsStack found = {0, 0, 0};
    if (stack->low || !task) return;
    ++Focalized_xp5Diag.stack_asks;
    if (!FM_StockDiagnostics_taskStack(task, &found) || !found.low) return;
    ++Focalized_xp5Diag.stack_found;
    *stack = found;
}

/* The two words the session's records compare (../session_log.c): the SD
 * card loader's guard state and the display stock composes for. */
static unsigned int guard_word(void)
{
    struct FM_StockDiagnosticsGuard guard = {0, 0, 0, 0, 0, 0, 0};
    (void)FM_StockDiagnostics_guard(&guard);
    return guard.state;
}

static unsigned int output_word(void) { return FM_StockDisplay_imageOutput(); }

void Focalized_xp5DiagStart(void)
{
    Focalized_logWords(guard_word, output_word);
    Focalized_xp5Diag.start_ms = FM_FocalHost_timestampMs();
    Focalized_xp5Diag.update_task = running_task();
}

void Focalized_xp5DiagMessage(uint32_t task, unsigned int code, unsigned int phase)
{
    if (!ui_stack.low) {
        Focalized_xp5Diag.ui_task = task;
        find_stack(task, &ui_stack);
    }
    (void)code;
    (void)phase;
}

void Focalized_xp5DiagRefresh(void)
{
    struct Focalized_Xp5Diag *diag = &Focalized_xp5Diag;
    const struct Focalized_Xp5StockWatch *watch = &Focalized_xp5StockWatch;
    struct FM_StockDiagnosticsLoader loader = {0, 0, 0, 0, 0, 0, 0};
    struct FM_StockDiagnosticsGuard guard = {0, 0, 0, 0, 0, 0, 0};
    struct FM_StockDiagnosticsRetreat retreat = {0, 0, 0, 0, 0, 0, 0};
    struct FM_FocalHostStorageUse storage = {0, 0, 0};
    uint16_t width = 0, height = 0;

    (void)FM_StockDiagnostics_loader(&loader);
    diag->loader[0] = loader.attempted;
    diag->loader[1] = loader.step;
    diag->loader[2] = loader.detail;
    (void)FM_StockDiagnostics_guard(&guard);
    (void)FM_StockDiagnostics_retreat(&retreat);
    diag->guard_state = guard.state;
    diag->first_page = guard.first_page;
    diag->soft = guard.soft;
    diag->hard = guard.hard;
    diag->polls = guard.polls;
    diag->pages_peak = guard.peak;
    diag->pages_now = guard.last;
    diag->max_step = retreat.max_step;
    diag->drains = retreat.drains;
    diag->forced = retreat.forced;

    find_stack(diag->ui_task, &ui_stack);
    find_stack(diag->update_task, &update_stack);
    if (ui_stack.low) {
        diag->ui_stack_bytes = ui_stack.bytes;
        diag->ui_stack_used = FM_StockDiagnostics_stackUsed(&ui_stack);
    }
    if (update_stack.low) {
        diag->update_stack_bytes = update_stack.bytes;
        diag->update_stack_used = FM_StockDiagnostics_stackUsed(&update_stack);
    }

    FM_FocalHost_storageUse(&storage);
    diag->storage_bytes = storage.bytes;
    diag->storage_used = storage.used;
    diag->storage_peak = storage.peak;

    diag->reads_full = watch->full;
    diag->reads_skipped = watch->skipped;
    diag->messages = watch->all;

    diag->output = FM_StockDisplay_imageOutput();
    FM_StockDisplay_imageCanvas(&width, &height);
    diag->canvas_width = width;
    diag->canvas_height = height;

    diag->refreshed_ms = FM_FocalHost_timestampMs();
    ++diag->refreshes;
}

/* ---- The rows ------------------------------------------------------------- */

/* The facts for a row: read again when they are a second old. */
static const struct Focalized_Xp5Diag *facts(void)
{
    const struct Focalized_Xp5Diag *diag = &Focalized_xp5Diag;
    if (!diag->refreshes || FM_FocalHost_timestampMs() - diag->refreshed_ms >= REFRESH_MS)
        Focalized_xp5DiagRefresh();
    return diag;
}

static struct Focalized_Xp5Text row(struct FM_Text *out)
{
    out->resource = 0;
    return Focalized_xp5TextInto(out->utf8, sizeof out->utf8);
}

static void put_pair(struct Focalized_Xp5Text *text, uint32_t first, uint32_t second)
{
    Focalized_xp5TextNumber(text, first);
    Focalized_xp5TextPut(text, " / ");
    Focalized_xp5TextNumber(text, second);
}

/* Stock's page-table pages: now / at most / the image's first page. */
void Focalized_xp5DiagPagesText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    if (!diag->polls) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    put_pair(&text, diag->pages_now, diag->pages_peak);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, diag->first_page);
}

/* The counts at which the guard asks the image to stop and at which it
 * puts stock's words back regardless. */
void Focalized_xp5DiagLimitsText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    if (!diag->polls) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    put_pair(&text, diag->soft, diag->hard);
}

const char *Focalized_xp5GuardName(uint32_t state)
{
    /* FM_Xe5GuardState's order (lib/xe5-card-bundle). */
    static const char *const names[] = {"OFF", "WATCHING", "DRAINING", "RETREATED"};
    return state < sizeof names / sizeof names[0] ? names[state] : "?";
}

void Focalized_xp5DiagGuardText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    Focalized_xp5TextPut(&text, Focalized_xp5GuardName(diag->guard_state));
    if (diag->drains) {
        Focalized_xp5TextPut(&text, " ");
        Focalized_xp5TextNumber(&text, diag->drains);
        if (diag->forced) Focalized_xp5TextPut(&text, " FORCED");
    }
}

static void put_stack(struct FM_Text *out, uint32_t used, uint32_t bytes)
{
    struct Focalized_Xp5Text text = row(out);
    if (bytes)
        put_pair(&text, used, bytes);
    else
        Focalized_xp5TextPut(&text, "NOT KNOWN YET");
}

void Focalized_xp5DiagUiStackText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    put_stack(out, diag->ui_stack_used, diag->ui_stack_bytes);
}

void Focalized_xp5DiagUpdateStackText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    put_stack(out, diag->update_stack_used, diag->update_stack_bytes);
}

void Focalized_xp5DiagStorageText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    put_pair(&text, diag->storage_peak, diag->storage_bytes);
}

/* Full reads of stock's settings / questions of the closed app answered
 * without one / UI messages seen. */
void Focalized_xp5DiagReadsText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    put_pair(&text, diag->reads_full, diag->reads_skipped);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, diag->messages);
}

/* The display stock composes for (a number that only differs between the
 * rear screen and the viewfinder) and its canvas. */
void Focalized_xp5DiagOutputText(struct FM_Text *out)
{
    const struct Focalized_Xp5Diag *diag = facts();
    struct Focalized_Xp5Text text = row(out);
    Focalized_xp5TextNumber(&text, diag->output);
    Focalized_xp5TextPut(&text, ": ");
    Focalized_xp5TextNumber(&text, diag->canvas_width);
    Focalized_xp5TextPut(&text, " X ");
    Focalized_xp5TextNumber(&text, diag->canvas_height);
}

/* ---- The EVENT LOG page's rows -------------------------------------------- */

struct Focalized_Xp5LogRows Focalized_xp5LogRows;

/* FM_Log_copy gives at most this many records a call. */
enum { CHUNK = 16, PHASES = sizeof Focalized_xp5LogRows.phase_now / sizeof Focalized_xp5LogRows.phase_now[0] };
static struct FM_LogRecord chunk[CHUNK];

/* The ring from its oldest record to its newest, a chunk a call: the newest
 * record of each of the session's events is kept. A ring another task
 * writes at this moment is asked again a few times, then left for the next
 * second. */
static void read_ring(void)
{
    struct Focalized_Xp5LogRows *rows = &Focalized_xp5LogRows, next = {0};
    const struct FM_LogCapabilities *ring = FM_Log_capabilities();
    unsigned int after = 0, busy = 0, index;
    for (;;) {
        const int got = FM_Log_copy(after, ~0u, chunk, CHUNK);
        if (got < 0) {
            if (++busy > 8u) break;
            continue;
        }
        if (!got) break;
        for (index = 0; index < (unsigned int)got; ++index) {
            const struct FM_LogRecord *record = &chunk[index];
            switch (record->event) {
            case Focalized_Key:
                next.key_sequence = record->sequence;
                next.key_code = record->subject;
                next.key_release = record->argument1 & 1u;
                break;
            case Focalized_Guard:
                next.guard_sequence = record->sequence;
                next.guard_now = record->argument0;
                next.guard_before = record->argument1;
                break;
            case Focalized_Output:
                next.output_sequence = record->sequence;
                next.output_now = record->argument0;
                next.output_before = record->argument1;
                break;
            case Focalized_Phase:
                if (!next.phases) next.phase_first = record->argument1;
                if (next.phases == PHASES) {
                    unsigned int at;
                    next.phase_first = next.phase_now[0];
                    for (at = 1; at < PHASES; ++at) next.phase_now[at - 1u] = next.phase_now[at];
                    --next.phases;
                }
                next.phase_now[next.phases++] = record->argument0;
                break;
            default:
                break;
            }
        }
        next.held += (unsigned int)got;
        after = chunk[got - 1].sequence;
    }
    next.capacity = ring ? ring->capacity : 0u;
    next.read_ms = FM_FocalHost_timestampMs();
    next.reads = rows->reads + 1u;
    *rows = next;
}

static const struct Focalized_Xp5LogRows *log_rows(void)
{
    const struct Focalized_Xp5LogRows *rows = &Focalized_xp5LogRows;
    if (!rows->reads || FM_FocalHost_timestampMs() - rows->read_ms >= REFRESH_MS) read_ring();
    return rows;
}

static void put_change(struct Focalized_Xp5Text *text, uint32_t before, uint32_t now)
{
    Focalized_xp5TextNumber(text, before);
    Focalized_xp5TextPut(text, " > ");
    Focalized_xp5TextNumber(text, now);
}

/* Records the ring holds / the ring's size. */
void Focalized_xp5DiagEventsText(struct FM_Text *out)
{
    const struct Focalized_Xp5LogRows *rows = log_rows();
    struct Focalized_Xp5Text text = row(out);
    put_pair(&text, rows->held, rows->capacity);
}

/* The session's last phase changes, oldest first: the app's opens and
 * closes (session.h, Focalized_SessionState). */
void Focalized_xp5DiagLastPhasesText(struct FM_Text *out)
{
    const struct Focalized_Xp5LogRows *rows = log_rows();
    struct Focalized_Xp5Text text = row(out);
    unsigned int at;
    if (!rows->phases) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    Focalized_xp5TextNumber(&text, rows->phase_first);
    for (at = 0; at < rows->phases; ++at) {
        Focalized_xp5TextPut(&text, " > ");
        Focalized_xp5TextNumber(&text, rows->phase_now[at]);
    }
}

void Focalized_xp5DiagLastKeyText(struct FM_Text *out)
{
    const struct Focalized_Xp5LogRows *rows = log_rows();
    struct Focalized_Xp5Text text = row(out);
    if (!rows->key_sequence) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    Focalized_xp5TextHex(&text, rows->key_code);
    Focalized_xp5TextPut(&text, rows->key_release ? " UP" : " DOWN");
}

void Focalized_xp5DiagLastGuardText(struct FM_Text *out)
{
    const struct Focalized_Xp5LogRows *rows = log_rows();
    struct Focalized_Xp5Text text = row(out);
    if (!rows->guard_sequence) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    Focalized_xp5TextPut(&text, Focalized_xp5GuardName(rows->guard_before));
    Focalized_xp5TextPut(&text, " > ");
    Focalized_xp5TextPut(&text, Focalized_xp5GuardName(rows->guard_now));
}

void Focalized_xp5DiagLastOutputText(struct FM_Text *out)
{
    const struct Focalized_Xp5LogRows *rows = log_rows();
    struct Focalized_Xp5Text text = row(out);
    if (!rows->output_sequence) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    put_change(&text, rows->output_before, rows->output_now);
}

/* In the ABOUT group (about.c), after its rows; the loader's record is
 * that group's LOADER row. The rows that only read take no focus, so the
 * page's first screen of eight rows ends with the first that takes it: the
 * EVENT LOG page with what the shared ring holds, the newest of the
 * session's records in it, the watch's counts of UI messages, the display
 * stock composes for now and SAVE LOG. The ring records always, so the page
 * has no switch. The watch's counts moved there when the RENDERER row
 * came: a ninth row would have put the one row that takes the focus on a
 * second screen, and the EVENT LOG page had seven. The TIMES page is that
 * ninth row now, one step below EVENT LOG. A page inside a
 * group is not part of stock's own FUJIMOD entry (lib/menu-projection/xp5
 * lists no list inside a list), so both pages exist only in the app. */
FM_MENU(focalized_diagnostics,
    PAGE("DIAGNOSTICS",
        INFO(pages, "PAGES NOW/PEAK/FIRST", Focalized_xp5DiagPagesText),
        INFO(limits, "PAGE LIMITS SOFT/HARD", Focalized_xp5DiagLimitsText),
        INFO(guard, "GUARD", Focalized_xp5DiagGuardText),
        INFO(ui_stack, "UI STACK", Focalized_xp5DiagUiStackText),
        INFO(update_stack, "UILIB STACK", Focalized_xp5DiagUpdateStackText),
        INFO(storage, "STORAGE PEAK", Focalized_xp5DiagStorageText),
        INFO(renderer, "RENDERER NOW/REFUSED/STEP", Focalized_xp5RendererText),
        PAGE(log, "EVENT LOG",
            INFO(events, "EVENTS HELD/RING", Focalized_xp5DiagEventsText),
            INFO(last_phases, "LAST PHASES", Focalized_xp5DiagLastPhasesText),
            INFO(last_key, "LAST KEY", Focalized_xp5DiagLastKeyText),
            INFO(last_guard, "LAST GUARD", Focalized_xp5DiagLastGuardText),
            INFO(last_output, "LAST OUTPUT", Focalized_xp5DiagLastOutputText),
            INFO(output, "OUTPUT NOW", Focalized_xp5DiagOutputText),
            INFO(reads, "READS FULL/SKIP/MSG", Focalized_xp5DiagReadsText),
            COMMAND(focalized_save_log, TEXT(Focalized_xp5SaveLogText))),
        /* Key-to-frame times measured on the body (xp5_timing.h), in
         * milliseconds from the key: when the layout begins, is done, the
         * batch is built and the frame is finished, and the layouts the
         * key cost; for the newest opening and the newest key inside the
         * app. UNIT: frame asked, stock begins to paint, the unit begins,
         * the unit ends. MEAN: mean and longest of the keys held, and how
         * many. SAVE LOG writes every key held. */
        PAGE(times, "TIMES",
            INFO(time_open, "OPEN BEGIN LAID BUILT END / N", Focalized_xp5TimingOpenText),
            INFO(time_step, "KEY BEGIN LAID BUILT END / N", Focalized_xp5TimingStepText),
            INFO(time_unit, "UNIT ASKED PAINT BEGIN END", Focalized_xp5TimingUnitText),
            INFO(time_mean, "KEYS MEAN / LONGEST / N", Focalized_xp5TimingMeanText),
            INFO(time_counts, "KEYS / KHZ / STATUS READS", Focalized_xp5TimingCountsText))));
FM_MENU_ATTACH(focalized_diagnostics, IN(focalized_about), ORDER(2010));
