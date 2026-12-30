#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#include "target/fm_memory_provider.h"
#include "fm_memory_plan.h"

/* Two owners must never receive overlapping bytes. The provider reserves from
 * the body's fixed ranges and releases back into the same ledger. */

static unsigned int overlaps(struct FM_MemoryBlock a, struct FM_MemoryBlock b)
{
    uintptr_t first = (uintptr_t)a.address & 0x3fffffffu;
    uintptr_t second = (uintptr_t)b.address & 0x3fffffffu;
    return first < second + b.bytes && second < first + a.bytes;
}

/* Two instances of one buffer, a buffer that shares the first one's bytes,
 * and one the build never placed. */
#define PLACE 0x02490000u
static struct fm_memory_place places[] = {
    {PLACE, PLACE + 4096u, 0}, {PLACE + 4096u, PLACE + 8192u, 0}, {PLACE + 2048u, PLACE + 3072u, 0}, {0, 0, 0}};

struct fm_memory_place *FM_MemoryHost_places(unsigned int *count)
{
    *count = sizeof places / sizeof places[0];
    return places;
}

/* This check links no image: the provider has no linked spans. */
const unsigned int *FM_MemoryHost_linked;
unsigned int FM_MemoryHost_linkedCount;

/* Camera RAM up to the last fixed range's end, power-on filled. */
#define RAM_END 0x02568000u
static unsigned char *ram;

volatile void *FM_MemoryHost_view(unsigned int address)
{
    assert(address < RAM_END);
    return ram + address;
}

static void store(unsigned int address, uint32_t value)
{
    *(uint32_t *)(ram + address) = value;
}

static struct FM_MemoryGuard checked(void)
{
    struct FM_MemoryGuard guard;
    assert(FM_Memory_providerCheck(&guard));
    return guard;
}

/* The canary over the free bytes: only a store that no owner made counts,
 * and a block carries what was done to it while free into its reserve. */
static void guard_free_memory(void)
{
    struct FM_MemoryAvailability available;
    struct FM_MemoryBlock lease, odd;
    struct FM_MemoryGuard guard;
    unsigned int at;

    ram = malloc(RAM_END);
    assert(ram);
    for (at = 0; at < RAM_END; ++at) ram[at] = 0xff;
    assert(!FM_Memory_providerCheck(&guard));

    /* A lease taken before arming is filled when it is released. */
    lease = FM_Memory_providerReserve(4096, 64, FM_MEMORY_PRIVATE, 0);
    assert(lease.address);
    assert(FM_Memory_providerGuard() && FM_Memory_providerGuard());
    assert(FM_Memory_providerAvailable(&available));
    guard = checked();
    /* The free planned bytes are guarded, and are nobody else's to borrow. */
    assert(guard.guarded_bytes == available.free_bytes + 8192u);
    assert(!guard.damaged_words && !guard.first_damaged);

    /* The owner's own stores are not the canary's business. */
    at = (unsigned int)(uintptr_t)lease.address & 0x3fffffffu;
    store(at, 0);
    FM_Memory_providerRelease(lease);
    assert(!checked().damaged_words);

    /* A block whose bytes end inside a word: the rest of that word is free. */
    odd = FM_Memory_providerReserve(4097, 64, FM_MEMORY_DEVICE, 0);
    assert(odd.address);
    FM_Memory_providerRelease(odd);
    assert(!checked().damaged_words);

    /* A stranger's store into free bytes is seen on the next check... */
    store(0x02500000u, 0x12345678u);
    guard = checked();
    assert(guard.damaged_words == 1u);
    assert((uintptr_t)guard.first_damaged == 0x02500000u && guard.found == 0x12345678u);

    /* ...and when a reserve takes those bytes. */
    store(at + 64u, 7u);
    lease = FM_Memory_providerReserve(4096, 64, FM_MEMORY_PRIVATE, 0);
    assert(((uintptr_t)lease.address & 0x3fffffffu) == at);
    guard = checked();
    assert(guard.damaged_words == 1u && guard.reserved_damaged == 1u);
    assert((uintptr_t)guard.first_damaged == 0x02500000u);
    FM_Memory_providerRelease(lease);
    free(ram);
}

/* Device leases: held until released, and a withheld one keeps its bytes
 * out of every later reservation. Only the uncached alias the provider lent
 * names the lease. */
static void device_leases(void)
{
    struct FM_MemoryBlock device, private_block, again;
    uintptr_t at;

    device = FM_Memory_providerReserve(8192, 64, FM_MEMORY_DEVICE, 0);
    private_block = FM_Memory_providerReserve(4096, 64, FM_MEMORY_PRIVATE, 0);
    assert(device.address && private_block.address);
    at = (uintptr_t)device.address & 0x3fffffffu;
    assert(FM_Memory_providerHolds(device) && !FM_Memory_providerHolds(private_block));
    assert(!FM_Memory_providerHolds((struct FM_MemoryBlock){(void *)at, 8192, FM_MEMORY_CACHED}));
    assert(!FM_Memory_providerHolds((struct FM_MemoryBlock){device.address, 4096, FM_MEMORY_UNCACHED}));
    assert(!FM_Memory_providerWithhold(private_block));

    assert(FM_Memory_providerWithhold(device) && !FM_Memory_providerHolds(device));
    FM_Memory_providerRelease(device);
    assert(FM_Memory_providerWithhold(device));
    again = FM_Memory_providerReserve(8192, 64, FM_MEMORY_DEVICE, 0);
    assert(again.address && !overlaps(again, device));
    assert(FM_Memory_providerHolds(again));
    FM_Memory_providerRelease(again);
    assert(!FM_Memory_providerHolds(again) && !FM_Memory_providerWithhold(again));
    FM_Memory_providerRelease(private_block);
}

static struct FM_MemoryPlanFaults faults(void)
{
    struct FM_MemoryPlanFaults out;
    FM_Memory_providerPlanFaults(&out);
    return out;
}

/* A planned borrow gets its own bytes and nothing else does; only a broken
 * declaration is refused, and it is recorded. */
static void planned_places(void)
{
    struct FM_MemoryBlock a, b, again, filler[15];
    unsigned int i;

    /* Unplanned borrows until the table is full (device_leases left one entry
     * withheld): none gets a planned byte. */
    for (i = 0; i < 15u; ++i) {
        filler[i] = FM_Memory_providerReserve(0x8000, 64, FM_MEMORY_DEVICE, 0);
        assert(filler[i].address);
        assert(!overlaps(filler[i], (struct FM_MemoryBlock){(void *)(uintptr_t)PLACE, 8192, FM_MEMORY_CACHED}));
    }
    a = FM_Memory_providerReservePlanned(&places[0], 2, 4000, 32, FM_MEMORY_PRIVATE);
    b = FM_Memory_providerReservePlanned(&places[0], 2, 4096, 32, FM_MEMORY_DEVICE);
    assert((uintptr_t)a.address == PLACE && a.bytes == 4096 && a.view == FM_MEMORY_CACHED);
    assert((uintptr_t)b.address == (PLACE + 4096u) + 0x40000000u && b.view == FM_MEMORY_UNCACHED);
    assert(!faults().count);
    again = FM_Memory_providerPlannedBlock(a.address);
    assert(again.address == a.address && again.bytes == 4096 && again.view == FM_MEMORY_CACHED);
    assert(!FM_Memory_providerPlannedBlock(filler[0].address).address);

    assert(!FM_Memory_providerReservePlanned(&places[0], 2, 4096, 32, FM_MEMORY_DEVICE).address);
    assert(faults().count == 1 && faults().first == FM_MEMORY_PLAN_COUNT && faults().place == PLACE);
    assert(!FM_Memory_providerReservePlanned(&places[2], 1, 64, 32, FM_MEMORY_DEVICE).address);
    assert(faults().count == 2 && faults().first == FM_MEMORY_PLAN_COUNT);
    FM_Memory_providerRelease(a);
    a = FM_Memory_providerReservePlanned(&places[2], 1, 1024, 32, FM_MEMORY_PRIVATE);
    assert((uintptr_t)a.address == PLACE + 2048u);
    FM_Memory_providerRelease(a);
    assert(!FM_Memory_providerReservePlanned(&places[0], 1, 4097, 32, FM_MEMORY_PRIVATE).address);
    assert(!FM_Memory_providerReservePlanned(&places[3], 1, 64, 32, FM_MEMORY_PRIVATE).address);
    assert(faults().count == 4);

    /* A withheld place is never lent again. */
    assert(FM_Memory_providerHolds(b) && FM_Memory_providerWithhold(b) && !FM_Memory_providerHolds(b));
    FM_Memory_providerRelease(b);
    assert(places[1].held);
    places[1].held = 0;
    for (i = 0; i < 15u; ++i) FM_Memory_providerRelease(filler[i]);
}

int main(void)
{
    struct FM_MemoryBlock blocks[8];
    struct FM_MemoryAvailability available;
    unsigned int i, j, live = 0;

    assert(FM_Memory_providerAvailable(&available) && available.free_bytes > 0);
    assert(!FM_Memory_providerReserve(0, 4, FM_MEMORY_PRIVATE, 0).address);
    assert(!FM_Memory_providerReserve(16, 3, FM_MEMORY_PRIVATE, 0).address);

    for (i = 0; i < 4; ++i) {
        blocks[i] = FM_Memory_providerReserve(4096, 16, i & 1 ? FM_MEMORY_DEVICE : FM_MEMORY_PRIVATE, 0);
        assert(blocks[i].address);
        assert(((uintptr_t)blocks[i].address & 15u) == 0);
        for (j = 0; j < i; ++j) assert(!overlaps(blocks[i], blocks[j]));
    }
    assert(blocks[0].view == FM_MEMORY_CACHED);
    assert(blocks[1].view == FM_MEMORY_UNCACHED);

    /* A lease has no source in this provider and must refuse. */
    assert(!FM_Memory_providerReserve(64, 4, FM_MEMORY_PRIVATE, 1).address);

    for (i = 0; i < 4; ++i) FM_Memory_providerRelease(blocks[i]);
    blocks[live] = FM_Memory_providerReserve(4096, 16, FM_MEMORY_PRIVATE, 0);
    assert(blocks[live].address == blocks[0].address);
    FM_Memory_providerRelease(blocks[live]);
    device_leases();
    planned_places();
    guard_free_memory();
    return 0;
}
