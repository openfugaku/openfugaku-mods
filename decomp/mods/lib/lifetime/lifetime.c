/* The lifetime registry (x70_lifetime.h): held resources and stock stores in
 * one newest-first stack. Entries are claimed and dropped with interrupts
 * masked on the calling core, so timer callbacks, tasks and the USB control
 * context may all register and release. Masking (CPSR on ARM32, DAIF and a
 * lock word on AArch64) needs no stock routine, so every body links it. */
#include "x70mod.h"
#ifndef A7_CARD_TARGET
#include "api.h"
#endif
#include "x70_lifetime.h"

#ifndef X70_LIFETIME_CAPACITY
/* Bodies whose heap comes from lib/memory/xpp/native-heap rather than stock malloc. */
#if defined(XPP_TARGET) || defined(XP4_TARGET)
#define FM_LIFETIME_PROVIDED_HEAP 1
#endif
/* Sized from FM_lifetime_peak over the release walkthroughs:
 * at most 53 entries on X-E2S 1.11 and
 * 64 on X70 1.10, so 128 is twice the larger. AArch64 bodies are unmeasured;
 * their entries are 40 bytes and their mod sets register fewer. A7 card
 * bodies, unmeasured, keep 384. A full registry refuses the claim and fails
 * the walkthrough that filled it. */
#if defined(A7_CARD_TARGET)
#define X70_LIFETIME_CAPACITY 384
#else
#define X70_LIFETIME_CAPACITY 128
#endif
#endif

struct entry {
    x70_lifetime_stop stop;          /* 0: free or dropped */
    void *context;
    volatile unsigned int *address;  /* stock store: the word */
    unsigned int old, value;
    unsigned int next_free;          /* released-slot stack, index + 1 */
    unsigned int generation;         /* bumped on release: a stale handle misses */
};

static struct entry entries[X70_LIFETIME_CAPACITY];

#if defined(FM_LIFETIME_HOST_TEST)
/* Host check (tests/c-tests.json): one thread, nothing to mask. */
static unsigned int mask_interrupts(void) { return 0; }
static void restore_interrupts(unsigned int saved) { (void)saved; }
#elif defined(__aarch64__)
/* AArch64 bodies may run tasks on more than one core: masking IRQ and FIQ
 * (DAIF) keeps this core's interrupts out, and a lock word keeps the other
 * cores out while the registry changes. */
static unsigned int registry_lock;
static unsigned int mask_interrupts(void)
{
    unsigned long daif;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(daif) :: "memory");
    while (__atomic_exchange_n(&registry_lock, 1u, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&registry_lock, __ATOMIC_RELAXED)) {}
    return (unsigned int)daif;
}
static void restore_interrupts(unsigned int daif)
{
    __atomic_store_n(&registry_lock, 0u, __ATOMIC_RELEASE);
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)daif) : "memory");
}
#else
static unsigned int mask_interrupts(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) :: "memory");
    return cpsr;
}
static void restore_interrupts(unsigned int cpsr)
{
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
#endif
static unsigned int used;            /* entries[0, used) were claimed */
/* Sizing evidence, read by the walkthrough runner after every guide: the most
 * entries ever claimed at once, and the claims refused because the registry
 * was full (any refusal fails the guide). */
unsigned int FM_lifetime_peak, FM_lifetime_refused;
#if !defined(A7_CARD_TARGET) || defined(FM_LIFETIME_PROVIDED_HEAP)
static unsigned int free_memory_head; /* released heap entries, index + 1 */
#endif
static volatile unsigned int stopping;
static volatile unsigned int live;
static struct x70_lifetime_drain *drainers;
static volatile unsigned int quiescing, drain_pending;
static volatile unsigned int callbacks;  /* stock callbacks still to return */
static void claimed(void)
{
    ++live;
    if (used > FM_lifetime_peak) FM_lifetime_peak = used;
}

/* Heap entries have no public handle. A freed heap slot can be reused by a
 * later heap allocation without changing newest-first order for other stops. */
static int released_memory(void *block) { (void)block; return 0; }

/* A handle names its entry and the entry's generation, so releasing a handle
 * twice never drops a later owner of the same entry. */
#define HANDLE_INDEX(handle) (((unsigned int)(handle) & 0xffffu) - 1u)
#define HANDLE_GENERATION(handle) ((unsigned int)(handle) >> 16)
static int handle_of(unsigned int index)
{
    return (int)(((entries[index].generation & 0x7fffu) << 16) | (index + 1u));
}

/* Free a released entry (interrupts masked): heap allocations reuse it, and
 * released entries at the top of the stack are reclaimed, so a resource held
 * and released over and over (each shot, each menu open) reuses its entry
 * instead of filling the registry. */
static void drop(unsigned int index)
{
    struct entry *e = &entries[index];
    ++e->generation;
#if !defined(A7_CARD_TARGET) || defined(FM_LIFETIME_PROVIDED_HEAP)
    e->stop = released_memory;
    e->next_free = free_memory_head;
    free_memory_head = index + 1u;
#else
    e->stop = 0;
#endif
    while (used) {
        e = &entries[used - 1];
#if !defined(A7_CARD_TARGET) || defined(FM_LIFETIME_PROVIDED_HEAP)
        if (e->stop == released_memory) {
            unsigned int *link = &free_memory_head;
            while (*link && *link != used) link = &entries[*link - 1].next_free;
            if (*link) *link = e->next_free;
        } else
#endif
        if (e->stop) break;
        --used;
    }
}

static int claim(x70_lifetime_stop stop, void *context, volatile unsigned int *address,
                 unsigned int old, unsigned int value)
{
    unsigned int saved = mask_interrupts();
    int handle;
    if (stopping) {
        handle = X70_LIFETIME_STOPPING;
    } else if (used == X70_LIFETIME_CAPACITY) {
        handle = X70_LIFETIME_FULL;
        ++FM_lifetime_refused;
    } else {
        struct entry *e = &entries[used];
        e->stop = stop;
        e->context = context;
        e->address = address;
        e->old = old;
        e->value = value;
        handle = handle_of(used++);
        claimed();
    }
    restore_interrupts(saved);
    return handle;
}

int x70_lifetime_hold(x70_lifetime_stop stop, void *context)
{
    if (!stop) return X70_LIFETIME_FULL;
    return claim(stop, context, 0, 0, 0);
}

void x70_lifetime_release(int handle)
{
    unsigned int saved = mask_interrupts();
    unsigned int index = HANDLE_INDEX(handle);
    if (handle > 0 && index < used && entries[index].stop && entries[index].stop != released_memory &&
        (entries[index].generation & 0x7fffu) == HANDLE_GENERATION(handle)) {
        drop(index);
        --live;
    }
    restore_interrupts(saved);
}

int x70_lifetime_stopping(void) { return stopping != 0; }

#if defined(__aarch64__) || defined(FM_LIFETIME_HOST_TEST)
typedef __UINTPTR_TYPE__ held_address;
#define HELD_ALIAS_MASK (~(held_address)0)  /* one mapping per byte */
#else
typedef unsigned int held_address;
#define HELD_ALIAS_MASK 0x3fffffffu  /* the cached and uncached aliases of one byte */
#endif

static int within(held_address value, held_address start, held_address end)
{
    value &= HELD_ALIAS_MASK;
    return value >= start && value < end;
}

unsigned int x70_lifetime_held_in(const void *start, unsigned int bytes)
{
    held_address low = (held_address)start & HELD_ALIAS_MASK, high = low + bytes;
    unsigned int i, count = 0;
    unsigned int saved = mask_interrupts();
    for (i = 0; i < used; ++i) {
        const struct entry *e = &entries[i];
        if (e->stop && e->stop != released_memory && (within((held_address)e->stop, low, high) ||
                        within((held_address)e->context, low, high) ||
                        (e->address && within(e->value, low, high))))
            ++count;
    }
    restore_interrupts(saved);
    return count;
}
unsigned int x70_lifetime_live(void) { return live + callbacks + drain_pending; }
int x70_lifetime_drain_register(struct x70_lifetime_drain *drain)
{
    struct x70_lifetime_drain *entry;
    if(!drain || !drain->drain || quiescing || stopping)return -22;
    for(entry=drainers;entry;entry=entry->next)if(entry==drain)return -22;
    drain->next=drainers;drainers=drain;
    return 0;
}
unsigned int x70_lifetime_quiesce(void)
{
    struct x70_lifetime_drain *entry;
    unsigned int pending=0;
    quiescing=1;
    for(entry=drainers;entry;entry=entry->next)
        if(entry->drain(entry->context))++pending;
    drain_pending=pending;
    return pending;
}

void x70_callback_issued(void) { __sync_add_and_fetch(&callbacks, 1); }

void x70_callback_returned(void)
{
    unsigned int seen = callbacks;
    /* Never wrap: an unmatched return would hide a later outstanding one. */
    while (seen && !__sync_bool_compare_and_swap(&callbacks, seen, seen - 1)) seen = callbacks;
}

/* A store's stop: put the old word back unless another writer replaced ours. */
static int restore(void *context)
{
    struct entry *e = context;
    if (*e->address == e->value) *e->address = e->old;
    return 0;
}

int x70_stock_store(volatile void *address, unsigned int value)
{
    volatile unsigned int *word = address;
    unsigned int i;
    unsigned int saved;
    int result = 0;
    if ((held_address)address & 3) return X70_LIFETIME_FULL;
    saved = mask_interrupts();
    for (i = 0; i < used; ++i)
        if (entries[i].stop == restore && entries[i].address == word) break;
    if (stopping) {
        result = X70_LIFETIME_STOPPING;
    } else if (i < used) {
        /* The first recorded old value stays the one to restore. */
        entries[i].value = value;
    } else if (used == X70_LIFETIME_CAPACITY) {
        result = X70_LIFETIME_FULL;
        ++FM_lifetime_refused;
    } else {
        struct entry *e = &entries[used++];
        e->context = e;
        e->address = word;
        e->old = *word;
        e->value = value;
        e->stop = restore;
        claimed();
    }
    if (!result) *word = value;
    restore_interrupts(saved);
    return result;
}

/* Heap blocks are released during TEARDOWN after every held resource has stopped. */
#if defined(FM_LIFETIME_PROVIDED_HEAP)
extern void *FM_lifetime_heap_allocate(unsigned int bytes) __attribute__((weak));
#ifdef XP4_TARGET
extern void *FM_lifetime_heap_allocate_stock(unsigned int bytes) __attribute__((weak));
#endif
extern void FM_lifetime_heap_free(void *block) __attribute__((weak));
static void *FM_heap_allocate(unsigned int bytes)
{
    if (!FM_lifetime_heap_allocate || !FM_lifetime_heap_free) return 0;
    return FM_lifetime_heap_allocate(bytes);
}
#ifdef XP4_TARGET
static void *FM_heap_allocate_stock(unsigned int bytes)
{
    if (!FM_lifetime_heap_allocate_stock || !FM_lifetime_heap_free) return 0;
    return FM_lifetime_heap_allocate_stock(bytes);
}
#endif
static void FM_heap_free(void *block)
{
    if (FM_lifetime_heap_free) FM_lifetime_heap_free(block);
}
#elif !defined(A7_CARD_TARGET)
extern void *malloc(__SIZE_TYPE__ bytes);
extern void free(void *block);
#define FM_heap_allocate malloc
#ifdef XP4_TARGET
#define FM_heap_allocate_stock malloc
#endif
#define FM_heap_free free
#else
static void FM_heap_free(void *block) { (void)block; }
#endif

static int release_memory(void *block)
{
    FM_heap_free(block);
    return 0;
}

#if !defined(A7_CARD_TARGET) || defined(FM_LIFETIME_PROVIDED_HEAP)
static int claim_memory(void *block)
{
    unsigned int saved = mask_interrupts(), i;
    int result = X70_LIFETIME_FULL;
    if (stopping) result = X70_LIFETIME_STOPPING;
    else if (free_memory_head || used < X70_LIFETIME_CAPACITY) {
        i = free_memory_head ? free_memory_head - 1u : used++;
        struct entry *e = &entries[i];
        if (free_memory_head) free_memory_head = e->next_free;
        e->next_free = 0;
        e->context = block;
        e->address = 0;
        e->old = e->value = 0;
        e->stop = release_memory;
        claimed();
        result = 0;
    } else {
        ++FM_lifetime_refused;
    }
    restore_interrupts(saved);
    return result;
}

void *x70_malloc(unsigned int bytes)
{
    void *block = FM_heap_allocate(bytes);
    if (block && claim_memory(block) < 0) {
        FM_heap_free(block);
        block = 0;
    }
    return block;
}

#ifdef XP4_TARGET
void *x70_malloc_stock(unsigned int bytes)
{
    void *block = FM_heap_allocate_stock(bytes);
    if (block && claim_memory(block) < 0) {
        FM_heap_free(block);
        block = 0;
    }
    return block;
}
#endif

void *x70_calloc(unsigned int count, unsigned int size)
{
    unsigned int bytes = count * size, i;
    unsigned char *block;
    if (size && bytes / size != count) return 0;
    block = x70_malloc(bytes);
    if (block) for (i = 0; i < bytes; ++i) block[i] = 0;
    return block;
}

void x70_free(void *block)
{
    unsigned int i, saved;
    int found = 0;
    if (!block) return;
    saved = mask_interrupts();
    for (i = used; i--;)
        if (entries[i].stop == release_memory && entries[i].context == block) {
            drop(i);
            --live;
            found = 1;
            break;
        }
    restore_interrupts(saved);
    if (found) FM_heap_free(block);
}
#else
void *x70_malloc(unsigned int bytes) { (void)bytes; return 0; }
#ifdef XP4_TARGET
void *x70_malloc_stock(unsigned int bytes) { (void)bytes; return 0; }
#endif
void *x70_calloc(unsigned int count, unsigned int size) { (void)count; (void)size; return 0; }
void x70_free(void *block) { (void)block; }
#endif

static void stop_entries(int memory)
{
    unsigned int i = used;
    while (i--) {
        struct entry *e = &entries[i];
        x70_lifetime_stop stop = e->stop;
        if (!stop || stop == released_memory || (stop == release_memory) != memory) continue;
        if (stop(e->context) == 0) {
            unsigned int saved = mask_interrupts();
            if (e->stop) { e->stop = 0; --live; }
            restore_interrupts(saved);
        }
    }
}

unsigned int x70_lifetime_teardown(unsigned int hooks_stock)
{
    unsigned int i, held = 0;
    if(x70_lifetime_quiesce())return x70_lifetime_live();
    stopping = 1;
    stop_entries(0);
    for (i = 0; i < used; ++i)
        if (entries[i].stop && entries[i].stop != release_memory &&
            entries[i].stop != released_memory) ++held;
    held += callbacks;
    /* Memory last, and only after ROLLBACK: a held timer, task or session,
     * or a hook still entering the region, may touch it. */
    if (held || !hooks_stock) return held;
    stop_entries(1);
    return live + callbacks;
}
