#ifndef FM_ROW_CREW_H
#define FM_ROW_CREW_H

/* Rows of one calculation, shared out between the processors that can help. The calculation gives the same result
 * however the rows are shared out. The processors' caches may not see each other's changes before all rows are done, so a
 * lane writes no 32-byte line that another one reads or writes. */

struct FM_RowLane {
    unsigned int index; /* 0 is the caller's */
    int (*live)(const struct FM_RowLane *lane);
};

/* Do rows first up to last. Between steps of a few milliseconds ask FM_RowLane_live, and return at once when it is 0.
 * Another lane may run on a processor without floating point: declare each work given to a crew with FM_ROW_WORK. */
typedef void (*FM_RowWork)(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane);

/* At file scope, after the work's definition. The sections are FM_CORE1_CODE's and FM_CORE1_DISPATCH's (fm_mod_declarations.h),
 * whose build check refuses floating point in it and what it calls. A work calls through no pointer but FM_RowLane_live,
 * whose core-1 lane (lib/plane-bands) is FM_CORE1_CODE. */
#ifdef __arm__
#define FM_ROW_WORK(work) FM_ROW_WORK_AT(work, __COUNTER__)
#else
#define FM_ROW_WORK(work) struct FM_RowLane
#endif
#define FM_ROW_WORK_AT(work, n) FM_ROW_WORK_NAMED(work, n)
#define FM_ROW_WORK_NAMED(work, n) \
    static const FM_RowWork FM_row_work_##n __attribute__((used, section(".x70mod.core1_code"))) = (work); \
    static const FM_RowWork FM_row_work_dispatch_##n __attribute__((used, section(".x70mod.core1_dispatch"))) = (work)

struct FM_RowCrew {
    /* Do rows 0 up to `rows`; 0 when some of them were not done. `job` is `bytes` long, at most FM_ROW_JOB_BYTES. */
    int (*run)(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows);
};

#define FM_ROW_LANES 2u
#define FM_ROW_JOB_BYTES 64u

static inline int FM_RowLane_live(const struct FM_RowLane *lane)
{
    return !lane->live || lane->live(lane);
}

#endif
