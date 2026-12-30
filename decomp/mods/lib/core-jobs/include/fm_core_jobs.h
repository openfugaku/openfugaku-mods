#ifndef FM_CORE_JOBS_H
#define FM_CORE_JOBS_H
/* Work on core 1 that can never hold up or outlive its caller (X70 1.10).
 *
 * Submission never blocks: it takes a core-1 worker slot only if one is free
 * now, else returns 0 and the caller does the work on CPU0. Joining waits a
 * bounded time. Core 1 claims the job before reading whether it is still
 * live and CPU0 cancels before reading the claim, so at least one sees the
 * other: a job CPU0 cancels before the claim never runs, and one core 1
 * claimed either finishes or acknowledges the cancel. Waits are bounded by
 * the 10 ms kernel tick (with an iteration backstop should the tick ever
 * stop). A claimed job with no answer within the bound is abandoned: the
 * state latches stalled (quarantine) until core 1 has run the job's
 * completion, i.e. the job function returned and can write nothing more;
 * FM_CoreJobs_quarantined then releases it and core 1 is used again. A
 * caller has at most one request in a core-1 worker slot: until the stock
 * completion has freed that slot (after the job function returned, even for
 * a canceled job), further submissions run on CPU0, so a backed-up core 1
 * never collects slots that stock core-1 users wait for.
 *
 * Ownership rule: a job writes only storage private to that job's caller
 * (its outputs, read by CPU0 only after a successful join), never storage
 * that anyone reads without joining, such as an image plane handed to the
 * encoder (lib/plane-bands' in-place scheme is the one bounded exception:
 * each write is inside a claimed band with interrupts masked). A stalled job
 * can resume at any time and complete its writes.
 * While stalled (FM_CoreJobs_quarantined returns 1), the caller must not
 * reuse the job's storage. */

/* The 10 ms kernel tick. */
#define FM_CORE1_TICK_MS 10u
/* FM_CoreJobs_join's default budget, and the settle after a cancel. */
#define FM_CORE1_JOIN_TICKS 40u
#define FM_CORE1_SETTLE_TICKS 2u
/* An abandoned job core 1 has not returned from after this long: wedged. */
#define FM_CORE1_WEDGED_TICKS 3000u

#include "fm_core_job_state.h"

/* The job function, as the stock worker calls it: payload is the worker's
 * copy, which starts with the job's unsigned int nonce. Returns 0. */
typedef unsigned int (*FM_CoreJobFunction)(unsigned int payload, unsigned char length);

/* No floating point on core 1: on the X-E2S its first floating-point
 * instruction stopped core 1 for good (README.md, "No floating point").
 * FM_CoreJobs_submit records its job function with FM_CORE1_CODE
 * (fm_mod_declarations.h). Record every function a job calls through a
 * pointer, at file scope. */

/* CPU0. `payload` (4..0x10c bytes) starts with an unsigned int the library
 * sets to the job's nonce. Returns the nonce, or 0 when core 1 is stalled,
 * this caller's previous request still holds its slot, or no worker slot is
 * free now: then do the work on CPU0. */
unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *, FM_CoreJobFunction, void *payload, unsigned char length);
#define FM_CoreJobs_submit(core1, function, payload, length) __extension__({ \
    FM_CORE1_CODE(function); \
    (FM_CoreJobs_submit)(core1, function, payload, length); })
/* 1: core 1 refuses new jobs (FAST PROCESSING OFF). Zero (default): admit as HEAD. */
extern volatile unsigned int FM_CoreJobs_refused;

/* Core 1, before touching anything: 1 when the job is live, 0 after
 * acknowledging a cancel (then return without writing). */
int FM_CoreJobs_claim(struct FM_CoreJob *, unsigned int nonce);
/* Core 1, between steps of a claimed job: the same check and
 * acknowledgment, without a new claim. A job that checks before every step
 * writes at most the step in progress after CPU0 cancels. */
int FM_CoreJobs_stillLive(struct FM_CoreJob *, unsigned int nonce);
/* Core 1, between steps of a claimed job that never stops early (it
 * writes storage CPU0 reads only after a join, so a half-written result
 * must not be left): counts a step for FM_CoreJobs_joinMoving. */
void FM_CoreJobs_step(struct FM_CoreJob *, unsigned int nonce);
/* Core 1, after its outputs are written and cleaned to memory. */
void FM_CoreJobs_finish(struct FM_CoreJob *, unsigned int nonce);

/* CPU0: 1 when core 1 ran the job (its outputs are in memory); 0 when it
 * never will (do the work on CPU0); -1 when core 1 claimed it and did not
 * answer within `ticks` kernel ticks (plus the settle): the job is
 * abandoned, the state is stalled and the job's storage stays core 1's
 * until FM_CoreJobs_quarantined releases it. */
int FM_CoreJobs_joinWithin(struct FM_CoreJob *, unsigned int nonce, unsigned int ticks);
/* FM_CoreJobs_joinWithin with FM_CORE1_JOIN_TICKS. */
int FM_CoreJobs_join(struct FM_CoreJob *, unsigned int nonce);

/* CPU0: 1 while an abandoned job may still write its storage (stalled);
 * 0 when none is outstanding. When core 1 has since run the abandoned job's
 * completion, this releases the quarantine (stalled = 0, ++releases) and
 * returns 0: the storage is the caller's again (invalidate before reading
 * what core 1 wrote) and core 1 takes jobs again. FM_CoreJobs_submit calls it. */
int FM_CoreJobs_quarantined(struct FM_CoreJob *);
/* CPU0, for a job that counts its steps: 1 when core 1 ran it (its outputs
 * are in memory); 0 when it never will, because it was not claimed yet
 * and is canceled now; -1 when core 1 claimed it and its step count stood
 * still for `still_ticks` kernel ticks: abandoned, as for
 * FM_CoreJobs_joinWithin. While the count moves the wait has no limit
 * but the job's own length: a slow, healthy core 1 is never given up on,
 * and CPU0 never writes the job's storage before it returns. */
int FM_CoreJobs_joinMoving(struct FM_CoreJob *, unsigned int nonce, unsigned int still_ticks);

/* CPU0: 1 when an abandoned job is still outstanding `ticks` after it was
 * abandoned (core 1 truly wedged, e.g. FM_CORE1_WEDGED_TICKS). */
int FM_CoreJobs_wedged(struct FM_CoreJob *, unsigned int ticks);
/* The kernel tick, through one function a harness can stand in for. */
unsigned int FM_CoreJobs_ticks(void);

/* CPU0: cancel without waiting. A job core 1 never claimed will see the
 * cancel and write nothing, so core 1 stays usable. If it claimed the job
 * and has not finished, abandon it (latch stalled): the caller must never
 * consume its unpublished private outputs, even after a late cancel
 * acknowledgment or completion, and must not reuse its storage until
 * FM_CoreJobs_quarantined releases it. Published outputs with their own
 * ownership protocol may be snapshotted after this returns. */
void FM_CoreJobs_cancelQuarantine(struct FM_CoreJob *, unsigned int nonce);

/* Bounded waits of `ticks` kernel ticks, separate functions so a harness
 * can stand in for core 1: done (1) or not (0); after a cancel, done (1),
 * canceled (0) or none (-1). */
int FM_CoreJobs_wait(struct FM_CoreJob *, unsigned int nonce, unsigned int ticks);
int FM_CoreJobs_settle(struct FM_CoreJob *, unsigned int nonce, unsigned int ticks);
#endif
