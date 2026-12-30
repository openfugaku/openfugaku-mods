/* A guard against mod code that stops making progress (X-Processor 5, link
 * lib/lifetime). It samples a heartbeat word on the stock `timer` task, which
 * the hardware tick timer wakes on core 3, so it works while core 0 spins. On a
 * stall it writes the stock instruction back into every word of the table that
 * still holds the mod's, with cache maintenance, sets the release word a
 * spinning hook polls, and calls `stuck`.
 *
 * A runtime install's own hook words are its x70mod_words:
 *
 *     extern const struct FM_TimerGuardWord x70mod_words[];
 *     extern const unsigned int x70mod_words_count;
 *
 * Limits: after a fault that leaves core 0 with interrupts masked (an undefined
 * instruction), restoring words does not bring it back. A mod that wants the
 * camera to restart then calls FM_CameraRestart_withoutFlush (lib/restart;
 * unsaved settings are lost) from `stuck`, once periods shows that the release
 * did not help. FM_CameraRestart_request does nothing there: its power-off runs
 * on core 0. The runtime's TEARDOWN and ROLLBACK stop the guard's timer with
 * every other lifetime timer; any other way of freeing or replacing the region
 * first calls FM_TimerGuard_stop until it returns 0. Emulator results only.
 *
 * After a trip and ROLLBACK: a restored word counts as stock, so ROLLBACK
 * accepts the mix of restored and installed words and runs TEARDOWN, which stops
 * the guard's timer. With no word left installed it does not call
 * x70mod_rollback_ready, so a guard user must not depend on that call to undo
 * stock state it published. A host reads FM_TimerGuard_report: trial_xp5.py
 * refuses a trial that tripped, even when everything rolled back. */
#ifndef FM_TIMER_GUARD_H
#define FM_TIMER_GUARD_H

#include <stdint.h>

/* One hook word; the layout of the runtime installer's x70mod_words entries. */
struct FM_TimerGuardWord {
    uint64_t address;
    unsigned int stock;   /* written back */
    unsigned int hooked;  /* only a word still holding this is written */
};

/* Set the configuration, leave the rest zero, and keep the object for as long
 * as the region. */
struct FM_TimerGuard {
    /* 0 means idle. Any other value left unchanged for stalePeriods samples in
     * a row is a stall: write a new value to show progress, 0 before waiting. */
    const volatile unsigned int *heartbeat;
    volatile unsigned int *release;          /* set to 1 after the restore; may be 0 */
    const struct FM_TimerGuardWord *words;
    unsigned int wordCount;
    unsigned int periodMs, stalePeriods;
    /* Called for every sample of a stall, after the restore and release, on
     * the sampling task: it must not block or call the UI. periods counts from
     * 0. May be 0. */
    void (*stuck)(struct FM_TimerGuard *guard, unsigned int periods);
    /* Results. */
    volatile unsigned int tripped, restored;
};

/* What the guard did since the image was loaded, for the host: it is never
 * reset, and `trips` is stored before the first word is written back. */
struct FM_TimerGuardReport {
    volatile unsigned int trips, restored;
};
extern struct FM_TimerGuardReport FM_TimerGuard_report;

#define FM_TimerGuard_BUSY 1

/* Start sampling: 0, or a negative refusal. One guard per region. */
int FM_TimerGuard_start(struct FM_TimerGuard *guard);
/* Stop sampling: 0 once nothing can call into the guard any more,
 * FM_TimerGuard_BUSY until then (call again later). */
int FM_TimerGuard_stop(struct FM_TimerGuard *guard);

#endif
