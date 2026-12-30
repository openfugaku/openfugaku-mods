#include "fm_xlut_slots.h"
#include "fm_xlut.h"
#include "fm_cardio_events.h"
#include "x70_lifetime.h"

/* One-shot callbacks are serialized on the task provided by lifetime.
 * Only that task changes storage. The transfer has room for at least
 * one excess byte and cardio's terminator, so oversized files fail. */
enum {
    LINE = 64,
    READ_BYTES = (FM_XLUT_FILE_BYTES + 2 + LINE - 1) & ~(LINE - 1),
    PINNED = 8,
};
static struct x70_timer timer;
static struct FM_CardioJob job;
static struct FM_Xlut *table;
static unsigned int reading;
static unsigned int selected, published;
static bool armed, waiting;

static void update(void);

static void schedule(void)
{
    if (!__atomic_exchange_n(&armed, true, __ATOMIC_ACQ_REL) &&
        x70_timer_start(&timer, X70_TIMER_ONESHOT, 20, update))
        __atomic_store_n(&armed, false, __ATOMIC_RELEASE);
}

static void completed(const struct FM_CardJobCompleted *event)
{
    if (event->job == &job || __atomic_load_n(&waiting, __ATOMIC_ACQUIRE))
        schedule();
}

FM_ON(FM_CardJobCompleted, completed);

void FM_Xlut_select(unsigned int slot)
{
    if (slot >= PINNED)
        slot = 0;
    if (__atomic_exchange_n(&selected, slot, __ATOMIC_ACQ_REL) != slot)
        schedule();
}

bool FM_Xlut_available(unsigned int slot)
{
    return slot && slot < PINNED && __atomic_load_n(&published, __ATOMIC_ACQUIRE) == slot;
}

const struct FM_Xlut *FM_Xlut_acquire(unsigned int slot)
{
    if (!slot || slot >= PINNED ||
        !__atomic_compare_exchange_n(&published, &slot, PINNED, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return NULL;
    return table;
}

void FM_Xlut_release(unsigned int slot)
{
    __atomic_store_n(&published, slot, __ATOMIC_RELEASE);
    if (__atomic_load_n(&selected, __ATOMIC_ACQUIRE) != slot)
        schedule();
}

static char *buffer(void)
{
    return (char *)(((uintptr_t)(table + 1) + LINE - 1) & ~(uintptr_t)(LINE - 1));
}

static void discard(void)
{
    if (table)
        x70_free(table);
    table = NULL;
}

static void update(void)
{
    __atomic_store_n(&armed, false, __ATOMIC_RELEASE);
    unsigned int slot = __atomic_load_n(&selected, __ATOMIC_ACQUIRE);
    if (reading) {
        if (job.state == FM_CARDIO_BUSY)
            return;
        /* A timed-out request may still own its buffer. Do not repurpose
         * it while a late storage callback can touch the bytes. */
        if (FM_Cardio_transferPending()) {
            __atomic_store_n(&waiting, true, __ATOMIC_RELEASE);
            if (FM_Cardio_transferPending())
                return;
        }
        unsigned int finished = reading;
        reading = 0;
        __atomic_store_n(&waiting, false, __ATOMIC_RELEASE);
        if (finished == slot) {
            char *data = buffer();
            uint64_t *nodes = (void *)(data + FM_XLUT_HEADER_BYTES);
            if (job.state == FM_CARDIO_DONE &&
                FM_Xlut_init(table, nodes, FM_XLUT_NODES, data, job.length) == FM_XLUT_OK)
                __atomic_store_n(&published, slot, __ATOMIC_RELEASE);
            else
                discard();
            return;
        }
    }
    unsigned int old = __atomic_load_n(&published, __ATOMIC_ACQUIRE);
    if (old == PINNED || (old && old == slot))
        return;
    if (old && !__atomic_compare_exchange_n(&published, &old, 0, false,
                                             __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    __atomic_store_n(&waiting, false, __ATOMIC_RELEASE);
    if (!slot) {
        discard();
        return;
    }
    if (!table)
        table = x70_malloc(sizeof(*table) + LINE - 1 + READ_BYTES);
    if (!table)
        return;

    char name[] = "LUT0.BIN";
    name[3] += slot;
    __atomic_store_n(&waiting, true, __ATOMIC_RELEASE);
    if (!FM_Cardio_read(&job, "FUJIMOD\\LUTS", name, buffer(), READ_BYTES)) {
        reading = slot;
        __atomic_store_n(&waiting, false, __ATOMIC_RELEASE);
    } else if (!FM_Cardio_busy()) {
        /* A completion racing admission has already scheduled the retry. */
        __atomic_store_n(&waiting, false, __ATOMIC_RELEASE);
        discard();
    }
}
