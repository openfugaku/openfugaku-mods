/* GRAIN EFFECT's store has one user on CPU0 at a time, and a shot that meets a settings build waits for it instead of
 * going without grain: grain.c's own protocol (grain_gate.h) between threads that stand in for the camera's tasks. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#define X70_SHARED
#include "../grain_gate.h"

volatile unsigned int x70_still_arms;

static volatile int store_users;                 /* tasks inside the store now */
static volatile unsigned int setting, built_setting, builds, sleeps;
static volatile int started, may_end;

static void use_store(void)
{
    assert(__sync_add_and_fetch(&store_users, 1) == 1);
    for (int turn = 0; turn < 3; ++turn)
        sched_yield();
    assert(__sync_sub_and_fetch(&store_users, 1) == 0);
}

/* A build the test holds open, for the settings it started with. */
static void held_build(void)
{
    const unsigned int now = setting;
    assert(__sync_add_and_fetch(&store_users, 1) == 1);
    started = 1;
    while (!may_end)
        sched_yield();
    built_setting = now;
    ++builds;
    assert(__sync_sub_and_fetch(&store_users, 1) == 0);
}

static void quick_build(void)
{
    built_setting = setting;
    use_store();
    __sync_add_and_fetch(&builds, 1);
}

static void *settings_task(void *unused)
{
    FM_GrainGate_build(held_build);
    return unused;
}

static void sleep_until_built(void)
{
    /* Once it may, the build can end between the shot's look at it and this. */
    assert(may_end || (film_grain_building && store_users == 1));
    /* What another task asks for now is the shot's to build. */
    if (++sleeps == 2)
        FM_GrainGate_build(quick_build);
    if (sleeps == 3)
        may_end = 1;
    sched_yield();
}

static void never(void)
{
    assert(!"a shot waited with no build running");
}

static void shot_ends(void)
{
    FM_GRAIN_BARRIER();
    film_grain_applying = 0;
}

/* The shot's prepare returns once the build has ended, with the store its own. */
static void a_shot_during_a_build_waits(void)
{
    pthread_t task;
    started = may_end = 0;
    builds = sleeps = 0;
    setting = 1;
    assert(!pthread_create(&task, NULL, settings_task, NULL));
    while (!started)
        sched_yield();
    FM_GrainGate_shot(sleep_until_built);
    assert(sleeps >= 3 && film_grain_applying);
    assert(builds == 1 && built_setting == 1 && !store_users);
    use_store();
    /* The task takes the flag once more for the setting asked for meanwhile, and leaves the store to the shot. */
    assert(!pthread_join(task, NULL));
    assert(builds == 1 && !film_grain_building);
    shot_ends();
}

/* A setting that changes while another task builds: no second build beside it, and the first builds again for it. */
static void a_change_during_a_build_is_built_after_it(void)
{
    pthread_t task;
    started = may_end = 0;
    builds = 0;
    setting = 1;
    assert(!pthread_create(&task, NULL, settings_task, NULL));
    while (!started)
        sched_yield();
    setting = 2;
    FM_GrainGate_build(quick_build);
    assert(!builds && film_grain_building);
    may_end = 1;
    assert(!pthread_join(task, NULL));
    assert(builds == 2 && built_setting == 2 && !film_grain_building);
}

/* A build leaves the store to a shot whose passes run or are still to run, and to core 1's request. */
static void a_build_backs_off(void)
{
    volatile unsigned int *const owners[] = {&film_grain_applying, &wanting, &x70_still_arms};
    for (unsigned int i = 0; i < sizeof owners / sizeof owners[0]; ++i) {
        builds = 0;
        *owners[i] = 1;
        FM_GrainGate_build(quick_build);
        assert(!builds && !film_grain_building);
        *owners[i] = 0;
        FM_GrainGate_build(quick_build);
        assert(builds == 1);
    }
    FM_GrainGate_shot(never);
    shot_ends();
}

enum { ROUNDS = 20000 };
static void yield(void) { sched_yield(); }
static void *changes(void *unused)
{
    for (int round = 0; round < ROUNDS; ++round)
        FM_GrainGate_build(quick_build);
    return unused;
}
static void *shots(void *unused)
{
    for (int round = 0; round < ROUNDS; ++round) {
        FM_GrainGate_shot(yield);
        use_store();                             /* every shot gets the store */
        shot_ends();
    }
    return unused;
}

/* Two tasks that change settings and one that shoots, at once. */
static void nobody_shares_the_store(void)
{
    pthread_t tasks[3];
    assert(!pthread_create(&tasks[0], NULL, changes, NULL) && !pthread_create(&tasks[1], NULL, changes, NULL) &&
           !pthread_create(&tasks[2], NULL, shots, NULL));
    for (int i = 0; i < 3; ++i)
        assert(!pthread_join(tasks[i], NULL));
    assert(!film_grain_building && !film_grain_applying);
}

int main(void)
{
    a_shot_during_a_build_waits();
    a_change_during_a_build_is_built_after_it();
    a_build_backs_off();
    nobody_shares_the_store();
    return 0;
}
