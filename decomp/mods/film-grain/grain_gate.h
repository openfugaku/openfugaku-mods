#ifndef FM_GRAIN_GATE_H
#define FM_GRAIN_GATE_H

/* Who may change GRAIN EFFECT's store on CPU0: a settings build or a shot's pass, never both and never two builds.
 * Any task may ask for a build, and a shot's task may preempt the one that builds. Each side raises its flag, then
 * reads the other's, so at least one of two that start together sees the other. A build that sees a shot leaves the
 * store to it: the shot's prepare builds what it needs. A shot that sees a build waits for its end, so it is always
 * grained. The wait cannot deadlock: it sleeps, so the building task runs whatever its priority, and a build waits
 * for no task. It has at most a claimed renewal on core 1 to wait for, which ends or, should core 1 stop, is given
 * up when its step count stands still (lib/grain store.c). No build starts work once the shot's flag is up, so a
 * shot waits for one build at most.
 * Included by grain.c and the host check (tests/grain_gate_check.c), which provide X70_SHARED. */
#define FM_GRAIN_BARRIER() __sync_synchronize()

X70_SHARED volatile unsigned int film_grain_building, film_grain_applying;
/* still_develops is between its checks and the end of its request to core 1. */
X70_SHARED static volatile unsigned int wanting;
/* A setting changed since the last build read them. */
static volatile unsigned int build_asked;
extern volatile unsigned int x70_still_arms;     /* lib/still-passes: stills whose passes are still to run */

/* Builds for the settings as they are now. While another task builds, that task builds again with them. */
static void FM_GrainGate_build(void (*build)(void))
{
    build_asked = 1;
    FM_GRAIN_BARRIER();
    while (build_asked && __sync_bool_compare_and_swap(&film_grain_building, 0u, 1u)) {
        build_asked = 0;
        FM_GRAIN_BARRIER();
        if (!film_grain_applying && !wanting && !x70_still_arms)
            build();
        FM_GRAIN_BARRIER();
        film_grain_building = 0;
        FM_GRAIN_BARRIER();
    }
}

/* A shot's prepare takes the store; film_grain_applying = 0 gives it back. */
static void FM_GrainGate_shot(void (*sleep)(void))
{
    film_grain_applying = 1;
    FM_GRAIN_BARRIER();
    while (wanting || film_grain_building)
        sleep();
    FM_GRAIN_BARRIER();
}
#endif
