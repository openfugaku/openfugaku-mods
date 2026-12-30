#ifndef FOCALIZED_UI_XP5_DIAGNOSTICS_H
#define FOCALIZED_UI_XP5_DIAGNOSTICS_H

/* The DIAGNOSTICS page of the app on X-Processor 5 bodies (FUJIMOD page,
 * ABOUT group): what the SD card loader and its page-table guard recorded,
 * how deep stock's UI tasks have used their stacks, how much of the
 * runtime's storage was taken at most, what the closed app asked of stock,
 * the display stock composes for, an event log and SAVE LOG, which writes
 * all of it as one text file to the SD card.
 *
 * What it costs:
 * - Nothing while the app is closed. No hook is added; the one call from
 *   the key filter (xp5/session.c) comes after the filter's return for the
 *   closed app, and the call at the first display update runs once.
 * - While the app is open, each UI message costs one test of the event
 *   log's switch and, until the UI task's stack is known, one lookup of it.
 *   With the log switched on a message is one entry of a fixed ring.
 * - The page's rows are read when the page is shown, at most once a
 *   second: the loader's words, two walks of a stack from its unused end
 *   to the first used byte, and counters this image already keeps.
 * - The card is written only after OK on SAVE LOG, by lib/cardio's worker
 *   from a timer of lib/lifetime, never from stock's UI task. */

#include <stdint.h>

/* ---- The page's facts (diagnostics.c) ------------------------------------ */

/* Read by checks and emulator runs: the page's facts as its last refresh
 * left them. */
struct Focalized_Xp5Diag {
    /* The first display update: its kernel time and the task that ends
     * stock's display updates; the task stock's UI messages are decided on,
     * from the first message with the app open. */
    uint32_t start_ms, update_task, ui_task;
    uint32_t refreshes, refreshed_ms;
    uint32_t loader[3];
    /* The guard's record (lib/stock-diagnostics, lib/xe5-card-bundle). */
    uint32_t guard_state, first_page, soft, hard, polls, pages_peak, pages_now;
    uint32_t max_step, drains, forced;
    /* A task's stack: its size and the bytes used at the deepest so far; 0
     * and 0 while the stack is not known. */
    uint32_t ui_stack_bytes, ui_stack_used, update_stack_bytes, update_stack_used;
    /* Calls that asked the tasks' records for a stack, and those answered. */
    uint32_t stack_asks, stack_found;
    /* The runtime's storage. */
    uint32_t storage_bytes, storage_used, storage_peak;
    /* The watch's counters (stock_watch.h): full reads of stock's settings,
     * questions of the closed app answered without one, UI messages seen. */
    uint32_t reads_full, reads_skipped, messages;
    /* The display stock composes for and its canvas. */
    uint32_t output, canvas_width, canvas_height;
};
extern struct Focalized_Xp5Diag Focalized_xp5Diag;

/* camera.c, once, at the first end of a stock display update. */
void Focalized_xp5DiagStart(void);
/* session.c, at a UI message with the app not closed, on the task that
 * decides it: `code` without its phase, the fm_input.h phase. */
void Focalized_xp5DiagMessage(uint32_t task, unsigned int code, unsigned int phase);
/* Read everything again now (the rows do when they are a second old). */
void Focalized_xp5DiagRefresh(void);

/* ---- The EVENT LOG page (diagnostics.c) ----------------------------------- */

/* The events are the shared ring's (lib/log): the session records its phase
 * changes, the open app's keys and the changes of the guard and of the
 * display stock composes for there (../session_log.c, on every body). This
 * body names the two words (Focalized_xp5DiagStart), shows the newest of
 * those records on the page, read through FM_Log_copy, and saves the ring
 * (savelog.c). It keeps no ring of its own. */

/* What the page's rows last read from the ring. Read by checks and emulator
 * runs. */
struct Focalized_Xp5LogRows {
    uint32_t read_ms, reads;
    /* Records the ring held, and the ring's size. */
    uint32_t held, capacity;
    /* The newest record of each kind (sequence 0: none), and the phase
     * changes, oldest first. */
    uint32_t key_sequence, key_code, key_release;
    uint32_t guard_sequence, guard_now, guard_before;
    uint32_t output_sequence, output_now, output_before;
    uint32_t phases, phase_first, phase_now[4];
};
extern struct Focalized_Xp5LogRows Focalized_xp5LogRows;

/* ---- SAVE LOG (savelog.c) ------------------------------------------------- */

enum {
    FOCALIZED_XP5_LOG_BYTES = 8192,
    /* The snapshot's records: this body's ring (targets/xe5-112.json,
     * log_ring_capacity). A larger ring gives its newest. */
    FOCALIZED_XP5_LOG_RECORDS = 256,
    /* Of them, the newest as lines of the text file. */
    FOCALIZED_XP5_LOG_LINES = 64,
    /* The shooting display must have been at rest, with the app closed,
     * for this long at every look before the file is written. */
    FOCALIZED_XP5_LOG_QUIET_MS = 3000,
    FOCALIZED_XP5_LOG_LOOK_MS = 500,
    /* A request that has not found that rest after this many looks (one
     * minute) ends as failed, so no timer of ours keeps running beside a
     * camera that stays busy. */
    FOCALIZED_XP5_LOG_LOOKS = 120,
    FOCALIZED_XP5_LOG_NO_REST = -3,
    FOCALIZED_XP5_LOG_IDLE = 0,
    FOCALIZED_XP5_LOG_QUEUED,
    FOCALIZED_XP5_LOG_WRITING,
    FOCALIZED_XP5_LOG_SAVED,
    FOCALIZED_XP5_LOG_FAILED,
};

/* Read by checks and emulator runs. */
struct Focalized_Xp5SaveLog {
    uint32_t state;   /* FOCALIZED_XP5_LOG_* */
    uint32_t bytes;   /* both files' bytes */
    int32_t code;     /* the failure's status */
    uint32_t requests, looks, waits, starts;
    /* The task the write was queued from (never the UI task), and the
     * kernel time of the look since which every look found rest. */
    uint32_t write_task, quiet_since;
    uint32_t looks_left; /* of FOCALIZED_XP5_LOG_LOOKS, while queued */
    /* The file being waited for or written: 0 the records, 1 the text. */
    uint32_t step;
    uint32_t records; /* in the snapshot */
};
extern struct Focalized_Xp5SaveLog Focalized_xp5SaveLog;

/* The text file as plain ASCII with CRLF line ends into `out` (at most
 * `capacity` bytes, NUL included); its length. Refreshes the facts first;
 * the event lines are those of the last snapshot SAVE LOG took. */
unsigned int Focalized_xp5LogText(char *out, unsigned int capacity);
/* That snapshot: `count` records as FM_Log_copy gave them, the bytes of
 * FUJIMOD/XE5LOG.BIN. */
const void *Focalized_xp5LogRecords(unsigned int *count);
/* A look of SAVE LOG's timer, for a check that has no timer thread: what
 * the timer's callback runs. */
void Focalized_xp5SaveLogLook(void);

#endif
