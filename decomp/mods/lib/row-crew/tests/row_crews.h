#ifndef ROW_CREWS_H
#define ROW_CREWS_H
/* Crews for host tests: every row in the caller's lane, and two lanes that see nothing of each other's changes before
 * both are done, as two processors with caches of their own. */
#include "fm_row_crew.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define LINE 32u

static inline int run_alone(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    struct FM_RowLane lane = {0, 0};
    (void)crew;
    assert(bytes <= FM_ROW_JOB_BYTES);
    work(job, 0, rows, &lane);
    return 1;
}

/* `shared` is all the memory the lanes may change, 32-byte aligned. */
struct apart {
    struct FM_RowCrew crew;
    unsigned char *shared;
    unsigned int bytes;
};

static inline int run_apart(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    const struct apart *a = (const struct apart *)crew;
    unsigned char *before = malloc(a->bytes), *other = malloc(a->bytes);
    unsigned int i, split = rows * 3u / 7u;
    struct FM_RowLane lane = {1, 0};
    assert(before && other && bytes <= FM_ROW_JOB_BYTES && a->bytes % LINE == 0);
    memcpy(before, a->shared, a->bytes);
    work(job, 0, split, &lane);
    memcpy(other, a->shared, a->bytes);
    memcpy(a->shared, before, a->bytes);
    lane.index = 0;
    work(job, split, rows, &lane);
    for (i = 0; i < a->bytes; i += LINE)
        if (memcmp(other + i, before + i, LINE)) {
            assert(!memcmp(a->shared + i, before + i, LINE));
            memcpy(a->shared + i, other + i, LINE);
        }
    free(before);
    free(other);
    return 1;
}
#endif
