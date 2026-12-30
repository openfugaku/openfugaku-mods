/* Up to RESIDENT_ENTRIES computed tables kept between stills (resident.h). No firmware calls. */
#include "resident.h"

static const struct resident_ops *ops;
struct resident_entry resident_entries[RESIDENT_ENTRIES];
static volatile unsigned int wanted, working, publishing, held, reading;
static unsigned int clock, *own;
volatile unsigned int resident_built, resident_late, resident_failed, resident_waited;

void resident_init(const struct resident_ops *o)
{
    unsigned int i;
    ops = o;
    wanted = working = publishing = held = reading = 0;
    clock = 0;
    own = 0;
    for (i = 0; i < RESIDENT_ENTRIES; ++i)
        resident_entries[i].key = resident_entries[i].age = 0, resident_entries[i].nodes = 0;
    resident_built = resident_late = resident_failed = resident_waited = 0;
}

static struct resident_entry *find(unsigned int key)
{
    unsigned int i;
    for (i = 0; key && i < RESIDENT_ENTRIES; ++i)
        if (resident_entries[i].key == key && resident_entries[i].nodes)
            return &resident_entries[i];
    return 0;
}

static int any(void)
{
    unsigned int i;
    for (i = 0; i < RESIDENT_ENTRIES; ++i)
        if (resident_entries[i].nodes)
            return 1;
    return 0;
}

/* The entry a new table replaces: an empty one, else the least recently used that is not `keep`. */
static struct resident_entry *victim(unsigned int keep)
{
    struct resident_entry *best = 0;
    unsigned int i;
    for (i = 0; i < RESIDENT_ENTRIES; ++i) {
        struct resident_entry *e = &resident_entries[i];
        if (!e->nodes)
            return e;
        if (e->key != keep && (!best || e->age < best->age))
            best = e;
    }
    return best;
}

/* One build or release runs at a time, whichever task asks: the claim of `working` is atomic, and a claim refused
 * leaves the running one's alone. And work stores `working` and then reads `held`, a still's join stores `held` and then waits
 * for `working` to clear, each across a full barrier. So work never starts while a still holds the tables (the
 * still's finish schedules it again), and a still whose table is not stored waits for a build it finds running: a
 * build's leases are planned for one build (film_tables.c), and that build is most often of its own table. */
static int begin(void)
{
    if (__sync_lock_test_and_set(&working, 1u))
        return 0;
    __sync_synchronize();
    if (!held)
        return 1;
    working = 0;
    return 0;
}

static void end(void)
{
    __sync_synchronize();
    working = 0;
}

/* `resident_entries` changes only here, never while a still reads a stored table: the same pair of stores and reads
 * between `publishing` and `reading`. A still whose table is stored takes it at once, build running or not. */
static int publish(void)
{
    publishing = 1;
    __sync_synchronize();
    if (!reading)
        return 1;
    publishing = 0;
    return 0;
}

static void published(void)
{
    __sync_synchronize();
    publishing = 0;
}

static const unsigned int *stored(unsigned int key)
{
    struct resident_entry *e;
    reading = 1;
    __sync_synchronize();
    if (!publishing && (e = find(key)) != 0) {
        e->age = ++clock;
        return e->nodes;
    }
    reading = 0;
    return 0;
}

void resident_want(unsigned int key)
{
    struct resident_entry *e = find(key);
    wanted = key;
    if (e)
        e->age = ++clock;
    else if (ops && key)
        ops->schedule();
    else if (ops && any())
        ops->schedule_release();        /* again at each report: only a key 0 that lasts releases */
}

void resident_release(void)
{
    unsigned int i;
    if (wanted || held || !any())
        return;                         /* a still's finish schedules again */
    if (!begin()) {
        if (!held)
            ops->schedule_release();    /* a build runs */
        return;
    }
    if (publish()) {
        for (i = 0; i < RESIDENT_ENTRIES; ++i) {
            ops->release(resident_entries[i].nodes);
            resident_entries[i].key = 0, resident_entries[i].nodes = 0;
        }
        published();
    }
    end();
    if (wanted)
        ops->schedule();                /* asked for meanwhile, and refused */
}

void resident_work(void)
{
    unsigned int key = wanted;
    unsigned int *nodes;
    struct resident_entry *e;
    if (!key || find(key) || !begin())
        return;                                 /* held: a still's finish schedules again */
    /* The new table goes into storage of its own; the one it replaces is released only after it is whole, so a
     * shot never finds no table for a key that had one. When spare memory refuses, the oldest entry goes first. */
    nodes = ops->reserve(key);
    if (!nodes && (e = victim(key)) && e->nodes && publish()) {
        ops->release(e->nodes);
        e->key = 0, e->nodes = 0;
        published();
        nodes = ops->reserve(key);
    }
    /* A still that reads a stored table keeps the entries as they are: this one is dropped, and its finish
     * schedules the build again. */
    if (nodes && !ops->build(key, nodes) && publish()) {
        e = victim(key);
        ops->release(e->nodes);
        e->nodes = nodes;
        e->key = key;
        e->age = ++clock;
        ++resident_built;
        published();
        nodes = 0;
    }
    ops->release(nodes);
    end();
    if (wanted != key)
        ops->schedule();
}

const unsigned int *resident_join(unsigned int key)
{
    const unsigned int *nodes;
    unsigned int started, waited = 0;
    held = 1;
    __sync_synchronize();
    if ((nodes = stored(key)) != 0)
        return nodes;
    if (working) {
        started = ops->milliseconds();
        do {
            ops->wait();
            waited = ops->milliseconds() - started;
        } while (working && waited < RESIDENT_WAIT_MS);
        if (waited > resident_waited)
            resident_waited = waited;
        if (working) {                  /* the other task is stuck: this still goes without its table */
            ++resident_failed;
            return 0;
        }
    }
    if ((nodes = stored(key)) != 0)     /* the build that ran was of this table */
        return nodes;
    ++resident_late;
    own = ops->reserve(key);
    /* Spare memory refuses: the stored tables go back (work cannot run while this still holds, so nothing reads
     * them) and the still computes its own table into their room; finish schedules them again. */
    if (!own && any()) {
        unsigned int i;
        for (i = 0; i < RESIDENT_ENTRIES; ++i) {
            ops->release(resident_entries[i].nodes);
            resident_entries[i].key = 0, resident_entries[i].nodes = 0;
        }
        own = ops->reserve(key);
    }
    if (own && !ops->build(key, own))
        return own;
    ops->release(own);
    own = 0;
    ++resident_failed;
    return 0;
}

void resident_finish(void)
{
    if (!ops)
        return;
    ops->release(own);
    own = 0;
    reading = 0;
    held = 0;
    if (wanted && !find(wanted))
        ops->schedule();
    else if (!wanted && any())
        ops->schedule_release();
}
