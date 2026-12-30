/* The test crews give a calculation's rows to their lanes once each, and refuse lanes that share a line. */
#include "row_crews.h"
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define ROWS 10u
struct job { unsigned int *rows, pitch; };

static void count(const void *argument, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct job *job = argument;
    assert(FM_RowLane_live(lane));
    for (; first < last; ++first)
        job->rows[first * job->pitch] += first + 1u;
}

int main(void)
{
    struct job job = {0, LINE / 4u};
    const struct FM_RowCrew one = {run_alone};
    struct apart two = {{run_apart}, 0, ROWS * LINE};
    void *shared;
    unsigned int y;
    int status;
    assert(!posix_memalign(&shared, LINE, two.bytes));
    memset(shared, 0, two.bytes);
    two.shared = shared;
    job.rows = shared;
    assert(one.run(&one, count, &job, sizeof job, ROWS) && two.crew.run(&two.crew, count, &job, sizeof job, ROWS));
    for (y = 0; y < ROWS; ++y)
        assert(job.rows[y * job.pitch] == 2u * (y + 1u));
    job.pitch = 1; /* rows 3 and 4 in one line */
    if (!fork()) {
        (void)close(2);
        two.crew.run(&two.crew, count, &job, sizeof job, ROWS);
        _exit(0);
    }
    assert(wait(&status) > 0 && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    free(shared);
    return 0;
}
