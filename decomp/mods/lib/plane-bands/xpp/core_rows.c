/* The row crew of the X-Processor Pro bodies: a task of the mods' own on core 1. The two cores see each other's caches, so
 * no memory is maintained for the hand-over, and rows core 1 has not begun when the caller is done with its own are
 * taken back at once. */
#include <string.h>
#include "x70mod.h"
#include "fm_core_rows.h"
#include "fm_tasks.h"
#include "fm_stack_budget.h"

#define PRIORITY 12u
#define STACK_BYTES 4096 /* a plain number, for FM_STACK_TASK */

extern int dispatch_delay_request(int milliseconds);

enum { IDLE, GIVEN, TAKEN, DONE };
X70_SHARED static volatile unsigned int state;
X70_SHARED static volatile FM_TaskId waiting; /* the caller's, while it waits for DONE */
X70_SHARED struct FM_CoreRowsReached FM_CoreRows_reached;
static struct {
    FM_RowWork work;
    unsigned int rows;
    unsigned int job[FM_ROW_JOB_BYTES / 4u];
} given;
static struct FM_CoreRowsCounts counts;
static FM_TaskId helper;
static unsigned char stack[STACK_BYTES] __attribute__((aligned(8)));

static int changed(unsigned int from, unsigned int to)
{
    return __atomic_compare_exchange_n(&state, &from, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static int still_live(const struct FM_RowLane *lane)
{
    (void)lane;
    ++FM_CoreRows_reached.steps;
    return 1;
}

FM_STACK_TASK(help, STACK_BYTES);
static void help(void *context)
{
    (void)context;
    for (;;) {
        const struct FM_RowLane lane = {1u, still_live};
        FM_TaskId task;
        (void)FM_Tasks_park(helper, 0);
        if (!changed(GIVEN, TAKEN))
            continue;
        FM_CoreRows_reached = (struct FM_CoreRowsReached){FM_CoreRows_reached.nonce + 1u, given.work, 0};
        given.work(given.job, 0, given.rows, &lane);
        __atomic_store_n(&state, DONE, __ATOMIC_SEQ_CST);
        task = __atomic_load_n(&waiting, __ATOMIC_SEQ_CST);
        if (task)
            (void)FM_Tasks_wake(task);
    }
}

static int started(void)
{
    static const struct FM_TaskConfig config = {.channel = 0, .priority = PRIORITY, .stack_bytes = STACK_BYTES, .entry = help,
        .context = 0, .stack = stack, .name = "focus rows", .cores = 2u};
    return helper || FM_Tasks_start(&config, &helper);
}

/* Rows 0 up to `rows` to core 1; 0 when they stay with the caller. */
static int give(FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    if (!rows || !started())
        return 0;
    given.work = work;
    given.rows = rows;
    memcpy(given.job, job, bytes);
    __atomic_store_n(&state, GIVEN, __ATOMIC_SEQ_CST);
    if (FM_Tasks_wake(helper))
        return 1;
    return !changed(GIVEN, IDLE);
}

int FM_CoreRows_finish(void)
{
    const struct FM_RowLane lane = {0, 0};
    struct FM_TaskRunning running;
    if (__atomic_load_n(&state, __ATOMIC_SEQ_CST) == IDLE)
        return 1;
    if (changed(GIVEN, IDLE)) {
        ++counts.alone;
        given.work(given.job, 0, given.rows, &lane);
        return 1;
    }
    if (!FM_Tasks_current(&running))
        running.task = 0;
    __atomic_store_n(&waiting, running.task, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&state, __ATOMIC_SEQ_CST) != DONE)
        if (!FM_Tasks_park(running.task, 0)) /* not a task of the mods' own */
            (void)dispatch_delay_request(1);
    __atomic_store_n(&waiting, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&state, IDLE, __ATOMIC_SEQ_CST);
    ++counts.helped;
    return 1;
}

static int run(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    const struct FM_RowLane lane = {0, 0};
    int shared;
    (void)crew;
    if (bytes > sizeof given.job)
        return 0;
    shared = give(work, job, bytes, rows / 2u);
    counts.alone += !shared;
    work(job, shared ? rows / 2u : 0u, rows, &lane);
    return !shared || FM_CoreRows_finish();
}

static int run_ahead(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    const struct FM_RowLane lane = {0, 0};
    (void)crew;
    if (bytes > sizeof given.job)
        return 0;
    if (!give(work, job, bytes, rows)) {
        ++counts.alone;
        work(job, 0, rows, &lane);
    }
    return 1;
}

const struct FM_RowCrew *FM_CoreRows_on(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes)
{
    static const struct FM_RowCrew crew = {run};
    (void)shared, (void)shared_bytes, (void)picture, (void)picture_bytes;
    return &crew;
}

const struct FM_RowCrew *FM_CoreRows_ahead(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes)
{
    static const struct FM_RowCrew crew = {run_ahead};
    (void)shared, (void)shared_bytes, (void)picture, (void)picture_bytes;
    return &crew;
}

struct FM_CoreRowsCounts FM_CoreRows_takeCounts(void)
{
    struct FM_CoreRowsCounts taken = counts;
    counts = (struct FM_CoreRowsCounts){0, 0, 0};
    return taken;
}
