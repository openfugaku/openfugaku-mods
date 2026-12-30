#ifndef FM_STOCK_DIAGNOSTICS_H
#define FM_STOCK_DIAGNOSTICS_H

/* Stock's own records, and the memory around a mod image, read for a
 * diagnostic page: how many pages stock's page allocator has handed out,
 * how deep a stock task's stack has been used, what the SD card loader
 * reported, what kind of input a UI message is, and the state of stock's
 * UI.
 *
 * Every operation only reads. A body without a record answers 0 for it;
 * a caller shows the record as absent. The scan and stack helpers are
 * portable: they read the memory they are given, a bounded amount per
 * call, and write none of it. */

/* Stock's page allocator. `count` is the cell stock keeps of the pages it
 * has handed out from its pool, in order; freed pages are reused before a
 * new one, so the count only grows. `image_page` is the count at which the
 * allocator would hand out the page the caller's image starts in, given
 * its first byte (`limit` when the image lies outside the pool). */
struct FM_StockDiagnosticsPages {
    const volatile unsigned int *count;
    unsigned int limit;
    unsigned int image_page;
};
int FM_StockDiagnostics_pages(const void *image_start, struct FM_StockDiagnosticsPages *out);

/* A stock task's own stack, `bytes` from `low`, which the kernel filled
 * with `fill` when it made the task. Answers 0 while the task's record
 * names a stack that is not the task's own (a mod lends it one for a call)
 * or when the body has no task records; ask again later. */
struct FM_StockDiagnosticsStack {
    const volatile unsigned char *low;
    unsigned int bytes;
    unsigned int fill;
};
int FM_StockDiagnostics_taskStack(unsigned int task, struct FM_StockDiagnosticsStack *out);

/* The bytes of `stack` used at the deepest so far: from its top down to the
 * lowest byte that is not the fill. Reads up to the whole stack. */
unsigned int FM_StockDiagnostics_stackUsed(const struct FM_StockDiagnosticsStack *stack);

/* What the SD card loader recorded this boot: whether it made its attempt,
 * the step it reached or failed at, and the step's detail (lib/xe5-card-bundle
 * names them); then its times (lib/xe5-card-bundle FM_Xe5Times): 1 once its
 * three gate inputs held, the kernel tick (10 ms) of the receive that first
 * saw them, the tick before its open and the tick after its latest read, 0
 * where none came. All zero when nothing was loaded from the card. */
struct FM_StockDiagnosticsLoader {
    unsigned int attempted, step, detail;
    unsigned int held, held_tick, open_tick, read_tick;
};
int FM_StockDiagnostics_loader(struct FM_StockDiagnosticsLoader *out);

/* The page-table guard record the SD card loader keeps after its status
 * (three words) and times (four): words 7..13 of that block, which are
 * FM_Xe5Guard's state, first page, soft and hard limits, poll count, peak
 * and latest count. `state` matches FM_Xe5GuardState (0 off, 1 watching,
 * 2 draining, 3 retreated). `polls` is 0 until the guard has read the count.
 * The peak is the guard's own; this does not read the count cell again.
 * Answers 0 when this body has no such record; zeros are a guard that has
 * not polled yet. */
struct FM_StockDiagnosticsGuard {
    unsigned int state, first_page, soft, hard, polls, peak, last;
};
/* The rest of that record, words 14..20: the largest rise of the count
 * between two polls, the count and kernel tick at which a retreat started
 * and at which the hook words went back, how often the image was asked
 * whether it is ready, and 1 when the words went back before it was. */
struct FM_StockDiagnosticsRetreat {
    unsigned int max_step, start_count, start_tick, done_count, done_tick, drains, forced;
};
int FM_StockDiagnostics_retreat(struct FM_StockDiagnosticsRetreat *out);
int FM_StockDiagnostics_guard(struct FM_StockDiagnosticsGuard *out);

/* Stock's UI at this moment: the state word of its shooting screen (9 when
 * the shooting display is at rest) and the mark of the UI loop that it is
 * waiting for the camera side (the byte its message step reads to choose
 * how it receives; nonzero while it waits). Two loads; a body without the
 * records answers 0. */
struct FM_StockDiagnosticsUi {
    unsigned int screen, waiting;
};
int FM_StockDiagnostics_ui(struct FM_StockDiagnosticsUi *out);

/* How often the camera's focal-plane shutter has fired in its life, from the
 * record stock saves with its own counters: exposures with the mechanical
 * shutter and with the electronic front curtain, none with the electronic
 * shutter. Answers 0 on a body without the record. */
int FM_StockDiagnostics_shutterCount(unsigned int *count);

/* A read-only search of `start` to `end` for bytes that are not zero, a
 * bounded amount per step, round and round. A pass is clean when it found
 * none; `last_found` and `last_first` are the count and the first address
 * of the last whole pass, `found` and `first` those of the pass under way. */
struct FM_StockDiagnosticsScan {
    const volatile unsigned char *start, *end, *next;
    unsigned int passes;
    unsigned int found, last_found;
    const volatile unsigned char *first, *last_first;
};
void FM_StockDiagnostics_scanStart(struct FM_StockDiagnosticsScan *scan,
                                   const volatile unsigned char *start,
                                   const volatile unsigned char *end);
/* Reads at most `budget` bytes (at least one word) from where the last
 * step stopped; answers how many it read. A step that reaches the end
 * closes the pass and the next one starts at `start` again. */
unsigned int FM_StockDiagnostics_scanStep(struct FM_StockDiagnosticsScan *scan,
                                          unsigned int budget);

#endif
