#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "fm_allocators.h"
#include "offset_allocator_reference.h"
#include "tlsf.h"

#define CHECK(condition) do {                                                \
    if (!(condition)) {                                                      \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);    \
        failures++;                                                          \
    }                                                                        \
} while (0)

static int failures;
static unsigned char tlsf_storage[1024u * 1024u] __attribute__((aligned(4096)));

struct tlsf_free_report {
    unsigned int largest;
};

static bool largest_free_walker(void *pointer, size_t size, int used, void *user)
{
    (void)pointer;
    struct tlsf_free_report *report = user;
    if (!used && size > report->largest)
        report->largest = (unsigned int)size;
    return true;
}

static void check_tlsf_stats(struct FM_TLSF *tlsf)
{
    struct tlsf_free_report report = {0};
    void *control = tlsf->tlsf;
    struct FM_AllocatorStats stats;
    unsigned char *pool = (unsigned char *)control + tlsf_size(control);
    pool += 3 * (sizeof(void *) - 4u);
    tlsf_walk_pool(pool, largest_free_walker, &report);
    FM_TLSF_stats(tlsf, &stats);
    CHECK(stats.largest_free == report.largest);
}

static void check_empty(const struct FM_AllocatorStats *stats, unsigned int bytes)
{
    CHECK(stats->bytes == bytes);
    CHECK(stats->used == 0);
    CHECK(stats->live_allocations == 0);
}

static uint32_t random_word(uint32_t *state)
{
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    *state = value;
    return value;
}

static void check_offset_stats(struct FM_OffsetAllocator *allocator,
                               unsigned int expected_peak)
{
    const OffsetAllocator *storage =
        (const OffsetAllocator *)allocator->allocator;
    struct FM_AllocatorStats stats;
    const OffsetAllocatorNode *nodes = (const OffsetAllocatorNode *)storage->nodes;
    unsigned int unit = 1u << allocator->unit_shift;
    unsigned int used = (storage->maxSize - storage->freeStorage) * unit +
                        nodes[storage->maxAllocs].dataSize;
    unsigned int largest = 0;
    if (storage->freeOffset > 0 && storage->usedBinsTop != 0) {
        unsigned int top = 31u - (unsigned int)__builtin_clz(storage->usedBinsTop);
        unsigned int leaf = 31u - (unsigned int)__builtin_clz(storage->usedBins[top]);
        unsigned int index = (top << 3) | leaf;
        largest = index < 8 ? index : (8u | (index & 7u)) << ((index >> 3) - 1);
    }
    FM_OffsetAllocator_stats(allocator, &stats);
    largest *= unit;
    CHECK(stats.used == used);
    CHECK(stats.largest_free == largest);
    CHECK(stats.peak_used == expected_peak);
}

static void test_offset_allocator(void)
{
    const unsigned int capacity = 16;
    const unsigned int bytes = 64u * 1024u;
    unsigned int storage_bytes = FM_OffsetAllocator_storageBytes(capacity);
    void *storage = malloc(storage_bytes);
    struct FM_OffsetAllocator allocator;
    struct FM_AllocatorStats stats;
    CHECK(storage_bytes != 0);
    CHECK(storage != NULL);
    CHECK(FM_OffsetAllocator_create(&allocator, storage, capacity,
                                    0x10000000u, bytes, 8) == 0);

    for (unsigned int alignment = 1; alignment <= 4096; alignment <<= 1) {
        uintptr_t address = FM_OffsetAllocator_allocate(&allocator, 123,
                                                        alignment);
        CHECK(address != 0);
        CHECK((address & (alignment - 1)) == 0);
        CHECK(address >= 0x10000000u && address < 0x10000000u + bytes);
        CHECK(FM_OffsetAllocator_free(&allocator, address) == 0);
        FM_OffsetAllocator_stats(&allocator, &stats);
        check_empty(&stats, bytes);
    }

    uintptr_t first = FM_OffsetAllocator_allocate(&allocator, 256, 8);
    CHECK(first != 0);
    CHECK(FM_OffsetAllocator_free(&allocator, first + 8) == -1);
    CHECK(FM_OffsetAllocator_free(&allocator, first) == 0);
    CHECK(FM_OffsetAllocator_free(&allocator, first) == -1);
    CHECK(FM_OffsetAllocator_free(&allocator, 0x0fffffffu) == -1);
    FM_OffsetAllocator_stats(&allocator, &stats);
    check_empty(&stats, bytes);
    CHECK(stats.peak_used >= 256);
    free(storage);

    storage_bytes = FM_OffsetAllocator_storageBytes(capacity);
    storage = malloc(storage_bytes);
    CHECK(storage != NULL);
    CHECK(FM_OffsetAllocator_create(&allocator, storage, capacity,
                                    0x10000010u, bytes, 16) == 0);
    struct offset_live { uintptr_t address; unsigned int bytes; } live[capacity];
    unsigned int live_count = 0;
    unsigned int peak_used = 0;
    uint32_t state = 0x71c53a9du;
    for (unsigned int step = 0; step < 20000; step++) {
        uint32_t choice = random_word(&state);
        if (live_count && ((choice & 3u) == 0 || live_count == capacity)) {
            unsigned int index = random_word(&state) % live_count;
            CHECK(FM_OffsetAllocator_free(&allocator, live[index].address) == 0);
            live[index] = live[--live_count];
        } else {
            unsigned int size = 1 + random_word(&state) % bytes;
            unsigned int alignment = 1u << (random_word(&state) % 13);
            uintptr_t address = FM_OffsetAllocator_allocate(&allocator, size,
                                                           alignment);
            if (!address) {
                FM_OffsetAllocator_stats(&allocator, &stats);
                CHECK(stats.failures != 0);
                check_offset_stats(&allocator, peak_used);
                continue;
            }
            CHECK((address & (alignment - 1)) == 0);
            for (unsigned int index = 0; index < live_count; index++)
                CHECK(address + size <= live[index].address ||
                      live[index].address + live[index].bytes <= address);
            live[live_count++] = (struct offset_live) { address, size };
            FM_OffsetAllocator_stats(&allocator, &stats);
            if (stats.used > peak_used)
                peak_used = stats.used;
        }
        FM_OffsetAllocator_stats(&allocator, &stats);
        CHECK(stats.live_allocations == live_count);
        check_offset_stats(&allocator, peak_used);
    }
    while (live_count) {
        CHECK(FM_OffsetAllocator_free(&allocator,
                                     live[--live_count].address) == 0);
        check_offset_stats(&allocator, peak_used);
    }
    FM_OffsetAllocator_stats(&allocator, &stats);
    CHECK(stats.live_allocations == 0);
    check_empty(&stats, bytes);
    free(storage);

    const unsigned int limit_capacity = 8;
    storage_bytes = FM_OffsetAllocator_storageBytes(limit_capacity);
    storage = malloc(storage_bytes);
    CHECK(storage != NULL);
    CHECK(FM_OffsetAllocator_create(&allocator, storage, limit_capacity,
                                    0x11000000u, 4096, 8) == 0);
    uintptr_t addresses[8];
    for (unsigned int index = 0; index < 8; index++) {
        addresses[index] = FM_OffsetAllocator_allocate(&allocator, 16, 8);
        CHECK(addresses[index] != 0);
    }
    CHECK(FM_OffsetAllocator_allocate(&allocator, 16, 8) == 0);
    FM_OffsetAllocator_stats(&allocator, &stats);
    CHECK(stats.live_allocations == 8);
    CHECK(stats.failures == 1);
    for (unsigned int index = 0; index < 8; index++)
        CHECK(FM_OffsetAllocator_free(&allocator, addresses[index]) == 0);
    FM_OffsetAllocator_stats(&allocator, &stats);
    check_empty(&stats, 4096);
    free(storage);
}

static void test_tlsf_contracts(void)
{
    const unsigned int bytes = 1024u * 1024u;
    struct FM_TLSF tlsf;
    struct FM_AllocatorStats stats;
    CHECK(FM_TLSF_create(&tlsf, (uintptr_t)tlsf_storage, bytes) == 0);

    for (unsigned int alignment = 1; alignment <= 4096; alignment <<= 1) {
        uintptr_t address = FM_TLSF_allocate(&tlsf, 123, alignment);
        CHECK(address != 0);
        CHECK((address & 7) == 0);
        if (alignment >= 8)
            CHECK((address & (alignment - 1)) == 0);
        CHECK(address >= (uintptr_t)tlsf_storage &&
              address < (uintptr_t)tlsf_storage + bytes);
        CHECK(FM_TLSF_free(&tlsf, address) == 0);
        CHECK(tlsf_check(tlsf.tlsf) == 0);
        FM_TLSF_stats(&tlsf, &stats);
        check_empty(&stats, bytes);
        check_tlsf_stats(&tlsf);
    }

    CHECK(FM_TLSF_allocate(&tlsf, 0, 8) == 0);
    CHECK(FM_TLSF_allocate(&tlsf, bytes + 1, 8) == 0);
    CHECK(FM_TLSF_allocate(&tlsf, 0xffffffffu, 8) == 0);
    FM_TLSF_stats(&tlsf, &stats);
    CHECK(stats.failures == 3);

    uintptr_t address = FM_TLSF_allocate(&tlsf, 256, 8);
    CHECK(address != 0);
    CHECK(!FM_TLSF_contains(&(struct FM_TLSF) {0}, address));
    CHECK(FM_TLSF_free(&tlsf, address) == 0);
    CHECK(tlsf_check(tlsf.tlsf) == 0);
    FM_TLSF_stats(&tlsf, &stats);
    check_empty(&stats, bytes);
    CHECK(stats.peak_used >= 256);
    check_tlsf_stats(&tlsf);
}

struct live_allocation {
    uintptr_t address;
    unsigned int bytes;
};

static void test_tlsf_random(void)
{
    const unsigned int bytes = 1024u * 1024u;
    const unsigned int capacity = 256;
    struct FM_TLSF tlsf;
    struct live_allocation *live = calloc(capacity, sizeof(*live));
    unsigned int live_count = 0;
    uint32_t state = 0x6d2b79f5u;
    CHECK(live != NULL);
    CHECK(FM_TLSF_create(&tlsf, (uintptr_t)tlsf_storage, bytes) == 0);

    for (unsigned int step = 0; live && step < 400000; step++) {
        uint32_t choice = random_word(&state);
        if (live_count && ((choice & 3u) == 0 || live_count == capacity)) {
            unsigned int index = random_word(&state) % live_count;
            CHECK(FM_TLSF_free(&tlsf, live[index].address) == 0);
            live[index] = live[--live_count];
            continue;
        }
        unsigned int size = 1 + random_word(&state) % (64u * 1024u);
        unsigned int alignment = 8u << (random_word(&state) % 5);
        uintptr_t address = FM_TLSF_allocate(&tlsf, size, alignment);
        if (!address)
            continue;
        CHECK((address & (alignment - 1)) == 0);
        for (unsigned int index = 0; index < live_count; index++) {
            uintptr_t start = live[index].address;
            uintptr_t end = start + live[index].bytes;
            CHECK(address + size <= start || end <= address);
        }
        live[live_count++] = (struct live_allocation) { address, size };
        if ((step % 4000) == 0) {
            CHECK(tlsf_check(tlsf.tlsf) == 0);
            check_tlsf_stats(&tlsf);
        }
    }

    while (live_count) {
        CHECK(FM_TLSF_free(&tlsf, live[--live_count].address) == 0);
    }
    CHECK(tlsf_check(tlsf.tlsf) == 0);
    struct FM_AllocatorStats stats;
    FM_TLSF_stats(&tlsf, &stats);
    check_empty(&stats, bytes);
    CHECK(stats.peak_used != 0);
    CHECK(stats.largest_free > 900u * 1024u);
    check_tlsf_stats(&tlsf);

    uintptr_t remaining = FM_TLSF_allocate(&tlsf, 700u * 1024u, 8);
    CHECK(remaining != 0);
    CHECK(FM_TLSF_free(&tlsf, remaining) == 0);
    FM_TLSF_stats(&tlsf, &stats);
    check_empty(&stats, bytes);
    free(live);
}

int main(void)
{
    test_offset_allocator();
    test_tlsf_contracts();
    test_tlsf_random();
    if (failures) {
        fprintf(stderr, "%d failure%s\n", failures, failures == 1 ? "" : "s");
        return 1;
    }
    puts("allocator contracts passed");
    return 0;
}
