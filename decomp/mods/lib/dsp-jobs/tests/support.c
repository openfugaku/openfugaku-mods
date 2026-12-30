/* The synthetic mapping and the memory and caches test providers that every
 * dsp-jobs check links (support.h). */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_memory_map.h"
#include "fm_memory_map_host.h"
#include "support.h"
#include "target/fm_caches_provider.h"
#include "target/fm_memory_provider.h"

/* The first-level table, then one second-level table. */
#define TABLE 0x00100000u
#define TABLE_WORDS ((0x4000u + 0x400u) / 4u)
#define SECTION 2u
#define PAGE_TABLE 1u
#define AP_READ_WRITE (1u << 10)
#define AP_READ_ONLY ((1u << 10) | (1u << 15))
#define WRITE_BACK ((1u << 12) | 8u | 4u)
#define NON_CACHEABLE (1u << 12)
#define DEVICE 4u

uint8_t test_physical[TEST_PHYSICAL_BYTES];
static uint32_t table[TABLE_WORDS];

static void section(uint32_t address, uint32_t physical, uint32_t attributes)
{
    table[address >> 20] = physical | SECTION | attributes;
}

static const struct FM_MemoryMapHost mapping = {
    .registers = {.sctlr = 1u, .ttbcr = 0, .ttbr0 = TABLE, .dacr = 1u},
    .memory = table,
    .base = TABLE,
    .words = TABLE_WORDS,
};

void Test_powerOn(void)
{
    memset(table, 0, sizeof table);
    memset(test_physical, 0, sizeof test_physical);
    section(TEST_UNCACHED, TEST_UNCACHED, AP_READ_WRITE | NON_CACHEABLE);
    section(TEST_CACHED, TEST_CACHED, AP_READ_WRITE | WRITE_BACK);
    section(TEST_ELSEWHERE, TEST_ELSEWHERE_PHYSICAL, AP_READ_WRITE | WRITE_BACK);
    section(TEST_DEVICE, TEST_DEVICE, AP_READ_WRITE | DEVICE);
    section(TEST_READ_ONLY, TEST_READ_ONLY, AP_READ_ONLY | WRITE_BACK);
    section(TEST_SPLIT, 0x10200000u, AP_READ_WRITE | WRITE_BACK);
    section(TEST_SPLIT + TEST_SECTION, TEST_CACHED, AP_READ_WRITE | WRITE_BACK);
    section(TEST_NO_ACCESS, TEST_NO_ACCESS, WRITE_BACK);
    table[TEST_UNREADABLE >> 20] = 0x7f000000u | PAGE_TABLE;
    FM_MemoryMapHost_use(&mapping);
}

void *Test_at(uint32_t address)
{
    return (void *)(uintptr_t)address;
}

uint8_t *Test_cpu(const void *address)
{
    struct FM_MemoryMapRun run;
    assert(FM_MemoryMap_describe(address, 1, &run) && run.mapped);
    assert(run.physical >= TEST_PHYSICAL_BASE && run.physical - TEST_PHYSICAL_BASE < TEST_PHYSICAL_BYTES);
    return test_physical + (run.physical - TEST_PHYSICAL_BASE);
}

void Test_fill(const void *address, uint32_t bytes, uint8_t value)
{
    memset(Test_cpu(address), value, bytes);
}

int Test_filled(const void *address, uint32_t bytes, uint8_t value)
{
    const uint8_t *at = Test_cpu(address);
    uint32_t i;
    for (i = 0; i < bytes; ++i)
        if (at[i] != value) return 0;
    return 1;
}

/* memory: blocks lent from two arenas, never the same bytes twice. A device
 * block is held until it is released or withheld; a withheld block stays
 * withheld. */
enum { RECORD_FREE, RECORD_HELD, RECORD_RELEASED, RECORD_WITHHELD };
static struct {
    uintptr_t at;
    unsigned int bytes;
    int device, lease, state;
} records[32];
/* From 4 KiB into each section, so a region can sit just below a block. */
static uintptr_t cursors[2] = {TEST_UNCACHED + 0x1000u, TEST_CACHED + 0x1000u};
static int cached_arena;

void TestMemory_lendFrom(uint32_t arena)
{
    assert(arena == TEST_UNCACHED || arena == TEST_CACHED);
    cached_arena = arena == TEST_CACHED;
}

struct FM_MemoryBlock FM_Memory_providerReserve(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share,
                                                int lease)
{
    uintptr_t at = (cursors[cached_arena] + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
    uintptr_t end = (cached_arena ? TEST_CACHED : TEST_UNCACHED) + TEST_SECTION / 2u;
    unsigned int record = 0;
    while (record < sizeof records / sizeof records[0] && records[record].state != RECORD_FREE) ++record;
    if (record == sizeof records / sizeof records[0] || at > end || bytes > end - at)
        return (struct FM_MemoryBlock){0, 0, FM_MEMORY_UNCACHED};
    records[record].at = at;
    records[record].bytes = bytes;
    records[record].device = share == FM_MEMORY_DEVICE;
    records[record].lease = lease;
    records[record].state = RECORD_HELD;
    cursors[cached_arena] = at + bytes;
    return (struct FM_MemoryBlock){(void *)at, bytes, cached_arena ? FM_MEMORY_CACHED : FM_MEMORY_UNCACHED};
}

static int recordOf(struct FM_MemoryBlock block)
{
    unsigned int i;
    for (i = 0; i < sizeof records / sizeof records[0]; ++i)
        if (records[i].state != RECORD_FREE && records[i].at == (uintptr_t)block.address &&
            records[i].bytes == block.bytes)
            return (int)i;
    return -1;
}

struct FM_MemoryBlock FM_Memory_providerReservePlanned(struct fm_memory_place *places, unsigned int count,
                                                       unsigned int bytes, unsigned int alignment,
                                                       enum FM_MemoryShare share)
{
    (void)places; (void)count;
    return FM_Memory_providerReserve(bytes, alignment, share, 0);
}
struct FM_MemoryBlock FM_Memory_providerPlannedBlock(const void *storage)
{
    (void)storage;
    return (struct FM_MemoryBlock){0, 0, FM_MEMORY_UNCACHED};
}
void FM_Memory_providerPlanFaults(struct FM_MemoryPlanFaults *out) { *out = (struct FM_MemoryPlanFaults){0}; }

void FM_Memory_providerRelease(struct FM_MemoryBlock block)
{
    int record = recordOf(block);
    if (record >= 0 && records[record].state == RECORD_HELD) records[record].state = RECORD_RELEASED;
}

int FM_Memory_providerHolds(struct FM_MemoryBlock block)
{
    int record = recordOf(block);
    return record >= 0 && records[record].device && !records[record].lease &&
           records[record].state == RECORD_HELD;
}

int FM_Memory_providerWithhold(struct FM_MemoryBlock block)
{
    int record = recordOf(block);
    if (record < 0 || !records[record].device || records[record].lease ||
        (records[record].state != RECORD_HELD && records[record].state != RECORD_WITHHELD))
        return 0;
    records[record].state = RECORD_WITHHELD;
    return 1;
}

int FM_Memory_providerAvailable(struct FM_MemoryAvailability *out)
{
    (void)out;
    return 0;
}

void *FM_Memory_providerHeapAllocate(unsigned int bytes)
{
    (void)bytes;
    return 0;
}

void FM_Memory_providerHeapFree(void *block)
{
    (void)block;
}

const struct FM_MemoryCapabilities *FM_Memory_providerCapabilities(void)
{
    static const struct FM_MemoryCapabilities capabilities = {.uncached_view = 1};
    return &capabilities;
}

int FM_Memory_providerGuard(void)
{
    return 0;
}

int FM_Memory_providerCheck(struct FM_MemoryGuard *out)
{
    (void)out;
    return 0;
}

unsigned int FM_Memory_providerEnter(void)
{
    return 0;
}

void FM_Memory_providerLeave(unsigned int token)
{
    (void)token;
}

#ifndef DSP_JOBS_TEST_NO_CACHES
/* caches: by-line maintenance, recorded; no walk. */
struct TestCacheCall test_cache_calls[TEST_CACHE_CALLS];
unsigned int test_cache_count;

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    static const struct FM_CachesCapabilities capabilities = {.line_bytes = 64};
    return &capabilities;
}

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    assert(test_cache_count < TEST_CACHE_CALLS);
    test_cache_calls[test_cache_count++] = (struct TestCacheCall){storage, bytes, kind};
}

void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    (void)kind;
    assert(!"a DSP job never walks the whole cache through caches");
}

void *FM_CachesProvider_cached(void *storage)
{
    return storage;
}

void FM_CachesProvider_invalidateCode(void)
{
}

unsigned int TestCaches_calls(enum FM_CachesKind kind, const void *address, unsigned int bytes)
{
    unsigned int i, found = 0;
    for (i = 0; i < test_cache_count; ++i)
        if (test_cache_calls[i].kind == kind && test_cache_calls[i].storage == address &&
            test_cache_calls[i].bytes == bytes)
            ++found;
    return found;
}
#endif
