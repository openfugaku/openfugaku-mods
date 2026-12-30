#include <stdio.h>

#include "fm_movie_record_xp5_rules.h"

static int failed;

/* Feeds one state per step and compares the notices: S start, E end, . none. */
static void run(const char *name, const unsigned char *states, int count, const char *expected)
{
    bool announced = false;
    for (int i = 0; i < count; i++) {
        char got = ".SE"[FM_MovieRecordXp5_step(states[i], &announced)];
        if (got != expected[i]) {
            printf("%s: step %d state %u gave %c, expected %c\n", name, i, states[i], got, expected[i]);
            failed = 1;
        }
    }
}

#define RUN(name, expected, ...) do { \
    const unsigned char states[] = {__VA_ARGS__}; \
    run(name, states, (int)sizeof states, expected); \
} while (0)

int main(void)
{
    RUN("stop from 4", "..S...E.", 0, 2, 3, 3, 4, 4, 0, 0);
    RUN("stop from 5", "S.E", 3, 5, 0);
    RUN("aborted start", "...", 2, 1, 0);
    RUN("two recordings", "S.ES.E", 3, 4, 0, 3, 5, 0);
    RUN("resume while stopping", "S.....E", 3, 4, 3, 5, 3, 4, 0);
    RUN("back to standby", "S.E.", 3, 5, 2, 0);
    return failed;
}
