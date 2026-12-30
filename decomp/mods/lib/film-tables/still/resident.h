#ifndef FILM_TABLES_RESIDENT_H
#define FILM_TABLES_RESIDENT_H
/* Computed tables kept between stills (resident.c). A key names what a table is of (0: none wanted).
 *
 * A table is computed where the setting changes, never at the shot: resident_want records the key the next still
 * will ask for and schedules resident_work, which computes it on another task. Up to RESIDENT_ENTRIES tables stay,
 * so live view's key and a development's key for the same film are each computed once; the least recently used is
 * replaced, and only after its replacement is whole. Going back to the previous film computes its table again: a
 * third table did not fit X70 1.10's spare memory beside the other effects.
 *
 * A still never reads a half-built table or another setting's: resident_join finds a table by the still's own key,
 * and only a whole table is stored under a key. A still whose table is stored takes it at once and holds the tables
 * until its finish, so work never changes one a walk is reading. A still whose table is not stored waits for the
 * build it finds running, so one build runs at a time; when that build was of another table, or work had not
 * started, it computes its own copy and counts it in resident_late. When spare memory refuses that copy, the stored
 * tables are released for it, and only a copy that still cannot be had (resident_failed) leaves the still without a
 * table.
 *
 * A film without a table (key 0) releases them all, but only when key 0 is still wanted about 2 s after its last
 * report (schedule_release): at half-press the X-E2S reports key 0 and then the selected film's key, and releasing at the
 * 0 made the next report rebuild the table inside the shot, on the timer task then, and the shot never started
 * (color-chrome/shooting_menu/reala_ace in the emulator). */
#define RESIDENT_ENTRIES 2u
/* The longest a still waits for the build it found running, by the kernel's clock. The heaviest build measured in the
 * emulator took 109 ms, so only a stuck task reaches this. */
#define RESIDENT_WAIT_MS 2000u
/* A stored table; nodes 0 is an empty entry. The walkthroughs' session heap check reads the stored
 * nodes as storage the chosen film owns, not storage a menu left behind. */
struct resident_entry { unsigned int key, age; unsigned int *nodes; };
extern struct resident_entry resident_entries[RESIDENT_ENTRIES];
struct resident_ops {
    void *(*reserve)(unsigned int key);                 /* storage for key's table, or 0 */
    void (*release)(void *storage);                     /* 0 is accepted */
    int (*build)(unsigned int key, unsigned int *out);  /* 0: out holds key's table */
    void (*schedule)(void);                             /* run resident_work soon, on a task */
    void (*schedule_release)(void);                     /* run resident_release in about 2 s, replacing a pending
                                                           one */
    void (*wait)(void);                                 /* sleep, so the scheduled task runs, for up to one 10 ms tick */
    unsigned int (*milliseconds)(void);                 /* the kernel's clock, which wraps */
};
void resident_init(const struct resident_ops *ops);
/* Any task. The key the next still will ask for. */
void resident_want(unsigned int key);
/* The scheduled task. */
void resident_work(void);
/* The task schedule_release runs: releases every table while key 0 is still wanted. */
void resident_release(void);
/* The still's task. key's table for this still, or 0; held until resident_finish. */
const unsigned int *resident_join(unsigned int key);
void resident_finish(void);
/* Tables work published, tables a still computed for itself, stills left without a table, and the longest a still
 * waited for a running build, in milliseconds. */
extern volatile unsigned int resident_built, resident_late, resident_failed, resident_waited;
#endif
