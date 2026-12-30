/* EXR II memory: the body's checked fixed ranges are the one ledger over
 * that RAM. lib/spare-memory's EXR II client reserves through this provider,
 * so a block lent here can never overlap one a mod holds through
 * x70_spare_memory_reserve.
 *
 * A private block is the calling core's own storage and takes the cached
 * view; a block shared with the other core or a device takes the uncached
 * alias. The pool and heap sources stay with their existing allocators. */
#include "x70mod.h"
#include "memory_exr2_target.generated.h"
#include "../include/target/fm_memory_provider.h"
#include "../include/fm_memory_plan.h"
#include "fm_critical_sections.h"
#include "fm_memory_canary.h"

#include <stdint.h>

#define SPARE_RANGES 3u
/* Unplanned blocks held at once. A planned block takes none of these: its
 * place in the image records its holder. */
#define SPARE_RESERVATIONS 16u

/* Global for diagnostics: a USB readback or the emulator reads both tables
 * by name from the image's ELF. */
X70_SHARED struct {
    unsigned int start;
    unsigned int end;
} fm_memory_spare_leases[SPARE_RESERVATIONS];
/* Per lease: lent for device sharing, and withheld for the session (release
 * leaves a withheld lease in place, so its bytes are never lent again). */
#define LEASE_DEVICE 1u
#define LEASE_WITHHELD 2u
X70_SHARED unsigned char fm_memory_spare_lease_flags[SPARE_RESERVATIONS];
/* A held place's owner: PLACE_HELD, with LEASE_DEVICE and LEASE_WITHHELD as
 * above and PLACE_CACHED for the calling core's own view. */
#define PLACE_HELD 0x100u
#define PLACE_CACHED 0x200u
/* Global for diagnostics, as the lease table. */
X70_SHARED struct FM_MemoryPlanFaults fm_memory_plan_faults;
#ifndef FM_MEMORY_HOST_TEST
static X70_SHARED volatile unsigned int busy;
/* Every place the build filled in, in link order. */
extern struct fm_memory_place __x70mod_memory_places_start[];
extern struct fm_memory_place __x70mod_memory_places_end[];
#define PLACES_START __x70mod_memory_places_start
#define PLACES_END __x70mod_memory_places_end
#else
struct fm_memory_place *FM_MemoryHost_places(unsigned int *count);
static struct fm_memory_place *placesEnd(void)
{
    unsigned int count;
    struct fm_memory_place *places = FM_MemoryHost_places(&count);
    return places + count;
}
#define PLACES_START FM_MemoryHost_places(&(unsigned int){0})
#define PLACES_END placesEnd()
#endif

/* The image link script defines the region bounds and the spill range table
 * (decomp/tools/mod.py spill_range_table): start/end pairs for every spill
 * window, empty when the image has none. A spill split across windows is
 * not one span, so never bound it by the first start and the last end. */
extern char __x70mod_region_start[] __attribute__((weak));
extern char __x70mod_region_end[] __attribute__((weak));
extern const unsigned int __x70mod_spill_ranges_start[] __attribute__((weak));
extern const unsigned int __x70mod_spill_ranges_end[] __attribute__((weak));
/* The end of the image's declared region, which the link script defines. It
 * is 0 outside an SD image build: a pushed runtime guards nothing, since
 * another runtime may sit in the fixed ranges' free bytes. */
extern char __x70mod_region_limit[];

/* The free-memory canary (fm_memory_canary.h). Its words are written and read
 * through the uncached alias, so a device's store is seen and no dirty line
 * of ours can be written back over one. A canary word never shares a cache
 * line with a cached owner: words start at or above an owner's end on a line
 * bound, and every cached owner starts on one. */
X70_SHARED struct {
    unsigned int armed;
    unsigned int checked_words;
    unsigned int reserved_damaged;
    struct FM_MemoryCanaryDamage first;     /* the first damage seen */
} fm_memory_guard_state;

/* A body with fewer ranges repeats one as empty; an empty range is skipped.
 * Global for diagnostics, as the leases are. */
const struct {
    unsigned int start;
    unsigned int end;
} fm_memory_spare_ranges[SPARE_RANGES] = {
    { MEMORY_EXR2_MEMORY_SPARE_START_0, MEMORY_EXR2_MEMORY_SPARE_END_0 },
    { MEMORY_EXR2_MEMORY_SPARE_START_1, MEMORY_EXR2_MEMORY_SPARE_END_1 },
    { MEMORY_EXR2_MEMORY_SPARE_START_2, MEMORY_EXR2_MEMORY_SPARE_END_2 },
};

#ifdef FM_MEMORY_HOST_TEST
unsigned int FM_Memory_providerEnter(void) { return 0; }
void FM_Memory_providerLeave(unsigned int token) { (void)token; }
#else
unsigned int FM_Memory_providerEnter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    FM_Critical_spin(&busy);
    return cpsr;
}

void FM_Memory_providerLeave(unsigned int cpsr)
{
    FM_Critical_spinRelease(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
#endif

static unsigned int physical(unsigned int address)
{
    return address & ~MEMORY_EXR2_UNCACHED_ALIAS;
}

#ifdef FM_MEMORY_HOST_TEST
/* The host check maps camera addresses onto its own buffer. */
volatile void *FM_MemoryHost_view(unsigned int address);
#define GUARD_VIEW(address) FM_MemoryHost_view(address)
#else
#define GUARD_VIEW(address) ((volatile void *)(uintptr_t)((address) | MEMORY_EXR2_UNCACHED_ALIAS))
#endif

/* A span's last word counts when the span ends inside it: owners start on a
 * word bound, so the rest of that word is free too. Fill and check round
 * alike, so a span filled whole and later checked in parts agrees. */
static unsigned int wordEnd(unsigned int end)
{
    return (end + 3u) & ~3u;
}

static void guardFill(unsigned int start, unsigned int end)
{
    if (end > start) FM_MemoryCanary_fill(GUARD_VIEW(start), start, wordEnd(end));
}

/* Returns the changed words of the span and keeps the first ever seen. */
static unsigned int guardCheck(unsigned int start, unsigned int end)
{
    struct FM_MemoryCanaryDamage damage = {0, 0, 0};
    if (end <= start) return 0;
    fm_memory_guard_state.checked_words += FM_MemoryCanary_check(GUARD_VIEW(start), start, wordEnd(end), &damage);
    if (damage.words && !fm_memory_guard_state.first.words) fm_memory_guard_state.first = damage;
    return damage.words;
}

/* The linked image's spans: the mod region and, in an image build, each of
 * its spill ranges. None may hold a fixed-range block. */
#ifdef FM_MEMORY_HOST_TEST
/* The host check states the linked spans as start/end pairs. */
extern const unsigned int *FM_MemoryHost_linked;
extern unsigned int FM_MemoryHost_linkedCount;
#endif

static unsigned int linkedCount(void)
{
#ifdef FM_MEMORY_HOST_TEST
    return FM_MemoryHost_linkedCount;
#else
    return 1u + (unsigned int)(__x70mod_spill_ranges_end - __x70mod_spill_ranges_start) / 2u;
#endif
}

static int linked(unsigned int index, unsigned int *start, unsigned int *end)
{
#ifdef FM_MEMORY_HOST_TEST
    *start = FM_MemoryHost_linked[2u * index];
    *end = FM_MemoryHost_linked[2u * index + 1u];
#else
    if (index == 0) {
        *start = physical((unsigned int)__x70mod_region_start);
        *end = physical((unsigned int)__x70mod_region_end);
    } else {
        *start = physical(__x70mod_spill_ranges_start[2u * (index - 1u)]);
        *end = physical(__x70mod_spill_ranges_start[2u * (index - 1u) + 1u]);
    }
#endif
    return *end > *start;
}

/* The image's unused tail, when no fixed range already covers it. */
static int tail(unsigned int *start, unsigned int *end)
{
    unsigned int r;
#ifdef FM_MEMORY_HOST_TEST
    *start = *end = 0;
    return 0;
#else
    *start = physical((unsigned int)__x70mod_region_end);
    *end = physical((unsigned int)__x70mod_region_limit);
#endif
    if (!*start || *end <= *start) return 0;
    for (r = 0; r < SPARE_RANGES; ++r)
        if (fm_memory_spare_ranges[r].end > fm_memory_spare_ranges[r].start && *start < fm_memory_spare_ranges[r].end && fm_memory_spare_ranges[r].start < *end)
            return 0;
    return 1;
}

/* Calls visit for every span an unplanned borrow may not use until it answers
 * nonzero: the linked image, the unplanned leases and the planned places.
 * With only_held, a place counts only while it is held. In the lock. */
static int owners(int only_held, int (*visit)(unsigned int start, unsigned int end, void *context), void *context)
{
    const struct fm_memory_place *place;
    unsigned int i, start, finish;
    for (i = 0; i < linkedCount(); ++i)
        if (linked(i, &start, &finish) && visit(start, finish, context)) return 1;
    for (i = 0; i < SPARE_RESERVATIONS; ++i)
        if (fm_memory_spare_leases[i].end &&
            visit(fm_memory_spare_leases[i].start, fm_memory_spare_leases[i].end, context)) return 1;
    for (place = PLACES_START; place < PLACES_END; ++place)
        if (place->start && (!only_held || place->held) && visit(place->start, place->end, context)) return 1;
    return 0;
}

struct span { unsigned int start, end, found; };

/* The end of an owner that overlaps the span. */
static int blocks(unsigned int start, unsigned int end, void *context)
{
    struct span *span = context;
    if (span->start >= end || start >= span->end) return 0;
    span->found = end;
    return 1;
}

/* The nearest owner that starts after span->start and before span->end. */
static int follows(unsigned int start, unsigned int end, void *context)
{
    struct span *span = context;
    (void)end;
    if (start > span->start && start < span->end) span->end = start;
    return 0;
}

static unsigned int spareFit(unsigned int at, unsigned int end, unsigned int bytes,
                             unsigned int mask)
{
    for (;;) {
        struct span want;
        at = (at + mask) & ~mask;
        if (at > end || bytes > end - at) return 0;
        want = (struct span){at, at + bytes, 0};
        if (!owners(0, blocks, &want)) return at;
        at = want.found;
    }
}

/* The smallest fitting gap across the body's ranges. Small persistent blocks
 * otherwise split the only range large enough for a display buffer. */
static unsigned int spareReserve(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share)
{
    unsigned int token = FM_Memory_providerEnter(), i, r, at = 0, waste = ~0u;
    for (i = 0; i < SPARE_RESERVATIONS && fm_memory_spare_leases[i].end; ++i) {}
    for (r = 0; i < SPARE_RESERVATIONS && r < SPARE_RANGES; ++r) {
        unsigned int cursor = fm_memory_spare_ranges[r].start, candidate;
        if (fm_memory_spare_ranges[r].end <= fm_memory_spare_ranges[r].start) continue;
        while ((candidate = spareFit(cursor, fm_memory_spare_ranges[r].end, bytes, alignment - 1))) {
            struct span after = {candidate, fm_memory_spare_ranges[r].end, 0};
            unsigned int gap, used;
            (void)owners(0, follows, &after);
            gap = after.end;
            used = gap - candidate - bytes;
            if (used < waste) {
                at = candidate;
                waste = used;
            }
            if (gap == fm_memory_spare_ranges[r].end) break;
            cursor = gap;
        }
    }
    if (at) {
        fm_memory_spare_leases[i].start = at;
        fm_memory_spare_leases[i].end = at + bytes;
        fm_memory_spare_lease_flags[i] = share == FM_MEMORY_DEVICE ? LEASE_DEVICE : 0u;
        /* The bytes leave the canary: what changed them so far is a stranger. */
        if (fm_memory_guard_state.armed) fm_memory_guard_state.reserved_damaged += guardCheck(at, at + bytes);
    }
    FM_Memory_providerLeave(token);
    return at;
}

static int overlapsLease(unsigned int start, unsigned int end, unsigned int *holder)
{
    unsigned int i;
    for (i = 0; i < SPARE_RESERVATIONS; ++i)
        if (fm_memory_spare_leases[i].end > start && fm_memory_spare_leases[i].start < end &&
            fm_memory_spare_leases[i].end) {
            *holder = fm_memory_spare_leases[i].start;
            return 1;
        }
    return 0;
}

/* A place the plan put inside the image's own region or spill windows. */
static int overlapsImage(unsigned int start, unsigned int end, unsigned int *holder)
{
    unsigned int i, first, last;
    for (i = 0; i < linkedCount(); ++i)
        if (linked(i, &first, &last) && first < end && start < last) {
            *holder = first;
            return 1;
        }
    return 0;
}

static int overlapsPlace(unsigned int start, unsigned int end, unsigned int *holder)
{
    const struct fm_memory_place *place;
    for (place = PLACES_START; place < PLACES_END; ++place)
        if (place->held && place->start < end && start < place->end) {
            *holder = place->start;
            return 1;
        }
    return 0;
}

static void planFault(enum FM_MemoryPlanFault fault, unsigned int place, unsigned int holder)
{
    if (!fm_memory_plan_faults.count++) {
        fm_memory_plan_faults.first = fault;
        fm_memory_plan_faults.place = place;
        fm_memory_plan_faults.holder = holder;
    }
}

/* The held place that starts at a physical address. Places that share bytes
 * are never held together, so there is at most one. */
static struct fm_memory_place *heldPlace(unsigned int at)
{
    struct fm_memory_place *place;
    for (place = PLACES_START; place < PLACES_END; ++place)
        if (place->held && place->start == at) return place;
    return 0;
}

static int spareRelease(unsigned int address)
{
    unsigned int token = FM_Memory_providerEnter(), i, at = physical(address);
    int found = 0;
    struct fm_memory_place *place = heldPlace(at);
    if (place) {
        if (!(place->held & LEASE_WITHHELD)) {
            if (fm_memory_guard_state.armed) guardFill(place->start, place->end);
            place->held = 0;
            found = 1;
        }
        FM_Memory_providerLeave(token);
        return found;
    }
    for (i = 0; i < SPARE_RESERVATIONS; ++i)
        if (fm_memory_spare_leases[i].end && fm_memory_spare_leases[i].start == at) {
            if (fm_memory_spare_lease_flags[i] & LEASE_WITHHELD) break;
            /* A cached owner cleaned its lines before releasing them. */
            if (fm_memory_guard_state.armed) guardFill(fm_memory_spare_leases[i].start, fm_memory_spare_leases[i].end);
            fm_memory_spare_leases[i].start = fm_memory_spare_leases[i].end = 0;
            fm_memory_spare_lease_flags[i] = 0;
            found = 1;
            break;
        }
    FM_Memory_providerLeave(token);
    return found;
}

static struct FM_MemoryBlock block(unsigned int address, unsigned int bytes,
                                   enum FM_MemoryShare share)
{
    struct FM_MemoryBlock result = {0, bytes, FM_MEMORY_UNCACHED};
    if (share == FM_MEMORY_PRIVATE) {
        result.address = (void *)(uintptr_t)address;
        result.view = FM_MEMORY_CACHED;
    } else {
        result.address = (void *)(uintptr_t)(address | MEMORY_EXR2_UNCACHED_ALIAS);
    }
    return result;
}

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes,
                                                unsigned int alignment,
                                                enum FM_MemoryShare share,
                                                int lease)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    unsigned int address;
    /* No source to lend from: a lease refuses. */
    if (lease || !bytes || alignment < 4 || (alignment & (alignment - 1)) ||
        share > FM_MEMORY_DEVICE) return none;
    address = spareReserve(bytes, alignment, share);
    return address ? block(address, bytes, share) : none;
}

/* The build proved that every place has room beside every place held with it,
 * so a refusal here is a broken declaration, never a lack of memory. */
struct FM_MemoryBlock FM_Memory_providerReservePlanned(struct fm_memory_place *places, unsigned int count,
                                                       unsigned int bytes, unsigned int alignment,
                                                       enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    enum FM_MemoryPlanFault fault = FM_MEMORY_PLAN_COUNT;
    unsigned int token = FM_Memory_providerEnter(), i, at, end, holder = 0;
    for (i = 0; i < count && places[i].held; ++i) {}
    at = places[i < count ? i : 0].start;
    end = places[i < count ? i : 0].end;
    if (!at)
        fault = FM_MEMORY_PLAN_UNPLACED;
    else if (i < count) {
        if (bytes > end - at || (at & (alignment - 1u)))
            fault = FM_MEMORY_PLAN_SIZE;
        else if (overlapsImage(at, end, &holder))
            fault = FM_MEMORY_PLAN_IMAGE;
        else if (overlapsPlace(at, end, &holder) || overlapsLease(at, end, &holder))
            fault = FM_MEMORY_PLAN_SHARED;
        else
            fault = FM_MEMORY_PLAN_OK;
    }
    if (fault != FM_MEMORY_PLAN_OK) {
        planFault(fault, at, holder);
        FM_Memory_providerLeave(token);
        return none;
    }
    places[i].held = PLACE_HELD | (share == FM_MEMORY_DEVICE ? LEASE_DEVICE : 0u) |
                     (share == FM_MEMORY_PRIVATE ? PLACE_CACHED : 0u);
    if (fm_memory_guard_state.armed) fm_memory_guard_state.reserved_damaged += guardCheck(at, end);
    FM_Memory_providerLeave(token);
    return block(at, end - at, share);
}

struct FM_MemoryBlock FM_Memory_providerPlannedBlock(const void *storage)
{
    struct FM_MemoryBlock found = {0, 0, FM_MEMORY_UNCACHED};
    unsigned int token = FM_Memory_providerEnter();
    const struct fm_memory_place *place = heldPlace(physical((unsigned int)(uintptr_t)storage));
    if (place)
        found = block(place->start, place->end - place->start,
                      place->held & PLACE_CACHED ? FM_MEMORY_PRIVATE : FM_MEMORY_DEVICE);
    FM_Memory_providerLeave(token);
    return found;
}

void FM_Memory_providerPlanFaults(struct FM_MemoryPlanFaults *out)
{
    unsigned int token = FM_Memory_providerEnter();
    *out = fm_memory_plan_faults;
    FM_Memory_providerLeave(token);
}

void FM_Memory_providerRelease(struct FM_MemoryBlock block)
{
    if (block.address) spareRelease((unsigned int)(uintptr_t)block.address);
}

/* The device lease lent exactly as block (its uncached alias and length), or
 * SPARE_RESERVATIONS. In the lock. */
static unsigned int deviceLease(struct FM_MemoryBlock block)
{
    unsigned int i, at = physical((unsigned int)(uintptr_t)block.address);
    if ((uintptr_t)block.address != (uintptr_t)(at | MEMORY_EXR2_UNCACHED_ALIAS)) return SPARE_RESERVATIONS;
    for (i = 0; i < SPARE_RESERVATIONS; ++i)
        if (fm_memory_spare_leases[i].end && fm_memory_spare_leases[i].start == at &&
            fm_memory_spare_leases[i].end - at == block.bytes && (fm_memory_spare_lease_flags[i] & LEASE_DEVICE))
            break;
    return i;
}

/* The held device place lent exactly as block, or 0. In the lock. */
static struct fm_memory_place *devicePlace(struct FM_MemoryBlock block)
{
    unsigned int at = physical((unsigned int)(uintptr_t)block.address);
    struct fm_memory_place *place = heldPlace(at);
    return place && (uintptr_t)block.address == (uintptr_t)(at | MEMORY_EXR2_UNCACHED_ALIAS) &&
           place->end - at == block.bytes && (place->held & LEASE_DEVICE) ? place : 0;
}

int FM_Memory_providerHolds(struct FM_MemoryBlock block)
{
    unsigned int token = FM_Memory_providerEnter(), i = deviceLease(block);
    const struct fm_memory_place *place = devicePlace(block);
    int held = place ? !(place->held & LEASE_WITHHELD)
                     : i < SPARE_RESERVATIONS && !(fm_memory_spare_lease_flags[i] & LEASE_WITHHELD);
    FM_Memory_providerLeave(token);
    return held;
}

int FM_Memory_providerWithhold(struct FM_MemoryBlock block)
{
    unsigned int token = FM_Memory_providerEnter(), i = deviceLease(block);
    struct fm_memory_place *place = devicePlace(block);
    int withheld = place || i < SPARE_RESERVATIONS;
    if (place) place->held |= LEASE_WITHHELD;
    else if (withheld) fm_memory_spare_lease_flags[i] |= LEASE_WITHHELD;
    FM_Memory_providerLeave(token);
    return withheld;
}

/* Calls visit for every free gap of the fixed ranges, in the lock: the bytes
 * no one holds, or with only_held 0 the bytes an unplanned borrow can get. */
static void gaps(int only_held, void (*visit)(unsigned int start, unsigned int end, void *context),
                 void *context)
{
    unsigned int r;
    for (r = 0; r < SPARE_RANGES; ++r) {
        unsigned int cursor = fm_memory_spare_ranges[r].start;
        while (cursor < fm_memory_spare_ranges[r].end) {
            struct span here = {cursor, cursor + 1u, 0}, after = {cursor, fm_memory_spare_ranges[r].end, 0};
            if (owners(only_held, blocks, &here)) {
                cursor = here.found;
                continue;
            }
            (void)owners(only_held, follows, &after);
            visit(cursor, after.end, context);
            cursor = after.end;
        }
    }
}

static void count(unsigned int start, unsigned int end, void *context)
{
    struct FM_MemoryAvailability *out = context;
    unsigned int gap = end - start;
    out->free_bytes += gap;
    if (gap > out->largest_free_bytes) out->largest_free_bytes = gap;
}

int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out)
{
    struct FM_MemoryAvailability found = {0, 0};
    unsigned int token;
    if (!out) return 0;
    token = FM_Memory_providerEnter();
    gaps(0, count, &found);
    FM_Memory_providerLeave(token);
    /* A hint, so a caller may still fail to reserve. */
    *out = found;
    return 1;
}

static void fillGap(unsigned int start, unsigned int end, void *context)
{
    (void)context;
    guardFill(start, end);
}

static void checkGap(unsigned int start, unsigned int end, void *context)
{
    struct FM_MemoryGuard *out = context;
    out->guarded_bytes += end - start;
    out->damaged_words += guardCheck(start, end);
}

/* Fills every free byte once, before anything else can change it. A stock
 * store into these bytes between boot and now is not seen. */
int FM_Memory_providerGuard(void)
{
    struct FM_MemoryAvailability found = {0, 0};
    unsigned int token, start, end;
#ifndef FM_MEMORY_HOST_TEST
    if (!__x70mod_region_limit) return 0;
#endif
    token = FM_Memory_providerEnter();
    if (!fm_memory_guard_state.armed) {
        gaps(1, fillGap, 0);
        if (tail(&start, &end)) guardFill(start, end);
        gaps(1, count, &found);
        fm_memory_guard_state.armed = found.free_bytes || tail(&start, &end);
    }
    FM_Memory_providerLeave(token);
    return (int)fm_memory_guard_state.armed;
}

int FM_Memory_providerCheck(struct FM_MemoryGuard *out)
{
    struct FM_MemoryGuard found = {0, 0, 0, 0, 0, 0};
    unsigned int token, start, end;
    if (!out) return 0;
    token = FM_Memory_providerEnter();
    if (fm_memory_guard_state.armed) {
        gaps(1, checkGap, &found);
        if (tail(&start, &end)) checkGap(start, end, &found);
    }
    found.checked_words = fm_memory_guard_state.checked_words;
    found.reserved_damaged = fm_memory_guard_state.reserved_damaged;
    found.first_damaged = (void *)fm_memory_guard_state.first.first;
    found.found = fm_memory_guard_state.first.found;
    *out = found;
    FM_Memory_providerLeave(token);
    return (int)fm_memory_guard_state.armed;
}

/* Small heap blocks stay with lib/lifetime's x70_malloc for now; this
 * provider is the fixed-range ledger. */
void *FM_Memory_providerHeapAllocate(unsigned int bytes) { (void)bytes; return 0; }
void FM_Memory_providerHeapFree(void *block) { (void)block; }

static const struct FM_MemoryCapabilities capabilities = {1, 0};

const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void)
{
    return &capabilities;
}
