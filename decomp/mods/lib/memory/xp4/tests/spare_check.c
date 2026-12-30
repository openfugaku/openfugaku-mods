/* The X-Processor 4 spare-memory allocator on the host, with fake link bounds
 * (tests/c-tests.json defines them) and fake cache and core-1 hooks.
 *
 * Ranges (host/memory_xp4_target.generated.h) and the linked image:
 *   A 0x100000..0x140000: code region 0x110000..0x118000, bulk region
 *     0x130000..0x131000, so free gaps of 64 KiB, 96 KiB and 60 KiB;
 *   B 0x200000..0x208000: text region 0x200000..0x201000, a 28 KiB gap. */
#include <assert.h>
#include <stdint.h>
#include "fm_caches.h"
#include "x70_core1_caches.h"

void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment);
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_release(void *storage);

struct span { unsigned int start, end; };
static const struct span ranges[] = {{0x100000, 0x140000}, {0x200000, 0x208000}};
static const struct span linked[] = {{0x110000, 0x118000}, {0x130000, 0x131000}, {0x200000, 0x201000}};

static int core1_refuses;
static unsigned int registered, unregistered, claimed, transfers;
static uintptr_t last_unregistered, last_transfer;
static unsigned int last_registered_bytes, last_transfer_bytes;

int x70_core1_caches_register(const void *storage, unsigned int bytes)
{
    (void)storage;
    ++registered;
    last_registered_bytes = bytes;
    return !core1_refuses;
}
void x70_core1_caches_unregister(const void *storage)
{
    ++unregistered;
    last_unregistered = (uintptr_t)storage;
}
void *(FM_Caches_claim)(void *storage, unsigned int bytes, enum FM_CachesFlags flags)
{
    assert(flags == FM_CACHES_NONE && bytes);
    ++claimed;
    return storage;
}
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    ++transfers;
    last_transfer = (uintptr_t)storage;
    last_transfer_bytes = bytes;
    return 1;
}

static unsigned int lease(unsigned int bytes, unsigned int alignment)
{
    return (unsigned int)(uintptr_t)x70_spare_memory_reserve_cached(bytes, alignment);
}
static void give_back(unsigned int at) { x70_spare_memory_release((void *)(uintptr_t)at); }
static int overlaps(unsigned int at, unsigned int bytes, struct span span)
{
    return at < span.end && span.start < at + bytes;
}
static void check_placement(unsigned int at, unsigned int bytes, unsigned int alignment)
{
    unsigned int i, inside = 0;
    assert(at && at % alignment == 0);
    for (i = 0; i < sizeof ranges / sizeof *ranges; ++i)
        inside |= at >= ranges[i].start && at + bytes <= ranges[i].end;
    assert(inside);
    for (i = 0; i < sizeof linked / sizeof *linked; ++i)
        assert(!overlaps(at, bytes, linked[i]));
}

int main(void)
{
    unsigned int small, middle, large, aligned, at[16], i, j, count;

    /* No uncached alias: uncached storage is refused, and so are bad requests. */
    assert(!x70_spare_memory_reserve(64, 32));
    assert(!lease(0, 32) && !lease(64, 0) && !lease(64, 3) && !lease(64, 48) && !lease(0xffffffffu, 32));
    assert(!registered && !claimed);

    /* Each lease takes the smallest gap it fits, around the linked image. */
    small = lease(0x1000, 32);
    assert(small == 0x201000);
    assert(registered == 1 && last_registered_bytes == 0x1000 && claimed == 1);
    middle = lease(0xa000, 32);
    assert(middle == 0x131000);
    large = lease(0x11800, 32);
    assert(large == 0x118000);
    assert(!lease(0x19000, 32));
    check_placement(small, 0x1000, 32);
    check_placement(middle, 0xa000, 32);
    check_placement(large, 0x11800, 32);

    /* Release cleans and invalidates the lease, unregisters it from core 1 and frees it. */
    give_back(small);
    assert(unregistered == 1 && last_unregistered == 0x201000);
    assert(transfers == 1 && last_transfer == 0x201000 && last_transfer_bytes == 0x1000);
    /* The smallest gap now is the 20 KiB behind the middle lease, not range B's 28 KiB. */
    i = lease(0x1000, 32);
    assert(i == 0x13b000);
    give_back(i);
    give_back(middle);
    give_back(large);
    x70_spare_memory_release(0);
    give_back(0x100000); /* never leased: nothing to clean */
    assert(transfers == 4 && unregistered == 4);

    /* Sizes round up to 64 bytes, a whole cache line, and alignment to at least 64. */
    i = lease(1, 4);
    assert(i == 0x201000 && last_registered_bytes == 64);
    give_back(i);

    /* A large alignment lands on an aligned address in a gap, never on the image. */
    aligned = lease(0x1000, 0x10000);
    assert(aligned == 0x100000);
    check_placement(aligned, 0x1000, 0x10000);
    give_back(aligned);

    /* Core 1 refusing the lease frees its slot again. */
    core1_refuses = 1;
    j = claimed;
    assert(!lease(0x1000, 32));
    assert(claimed == j);
    core1_refuses = 0;
    assert(lease(0x1000, 32) == 0x201000);
    give_back(0x201000);

    /* At most 16 leases at once, none overlapping another or the image. */
    for (count = 0; count < 16; ++count) {
        at[count] = lease(0x2000, 32);
        assert(at[count]);
        check_placement(at[count], 0x2000, 32);
        for (j = 0; j < count; ++j)
            assert(!overlaps(at[count], 0x2000, (struct span){at[j], at[j] + 0x2000}));
    }
    assert(!lease(0x100, 32));
    for (i = 0; i < count; ++i)
        give_back(at[i]);
    assert(lease(0x100, 32) == 0x201000);
    return 0;
}
