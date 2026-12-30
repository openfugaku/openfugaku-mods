#ifndef DSP_JOBS_TEST_SUPPORT_H
#define DSP_JOBS_TEST_SUPPORT_H

/* What every dsp-jobs check links beside the shared code: a synthetic
 * short-descriptor mapping read by memory-map's host provider, physical
 * memory behind it, a memory provider that lends blocks inside it, and a
 * caches provider that records each range it is asked to maintain.
 *
 * Addresses below are the mapping's, never dereferenced on the host; the
 * CPU's view of them is Test_cpu. Each is a 1 MiB section:
 *
 *   TEST_UNCACHED    identity, Normal Non-cacheable: memory lends device blocks here
 *   TEST_CACHED      identity, Normal write-back: stock-like memory, or cached device blocks
 *   TEST_ELSEWHERE   Normal write-back at physical TEST_ELSEWHERE_PHYSICAL
 *   TEST_DEVICE      identity, Device
 *   TEST_READ_ONLY   identity, Normal write-back, privileged read only
 *   TEST_UNMAPPED    no translation
 *   TEST_SPLIT       Normal write-back at physical 0x10200000, and the next
 *                    section at physical TEST_CACHED, which does not follow on
 *   TEST_NO_ACCESS   identity, Normal write-back, no privileged access
 *   TEST_UNREADABLE  a second-level table outside physical memory */

#include <stdint.h>

#include "fm_caches.h"

#define TEST_UNCACHED 0x10000000u
#define TEST_CACHED 0x10100000u
#define TEST_ELSEWHERE 0x10200000u
#define TEST_ELSEWHERE_PHYSICAL 0x10300000u
#define TEST_DEVICE 0x10300000u
#define TEST_READ_ONLY 0x10400000u
#define TEST_UNMAPPED 0x10500000u
#define TEST_SPLIT 0x10600000u
#define TEST_NO_ACCESS 0x10800000u
#define TEST_UNREADABLE 0x10900000u
#define TEST_SECTION 0x00100000u

#define TEST_PHYSICAL_BASE 0x10000000u
#define TEST_PHYSICAL_BYTES 0x00400000u
extern uint8_t test_physical[TEST_PHYSICAL_BYTES];

/* Installs the mapping and clears physical memory. */
void Test_powerOn(void);
void *Test_at(uint32_t address);
/* The bytes at a mapped address, as the CPU stores and loads them. */
uint8_t *Test_cpu(const void *address);
void Test_fill(const void *address, uint32_t bytes, uint8_t value);
int Test_filled(const void *address, uint32_t bytes, uint8_t value);

/* Where the memory provider lends the next blocks from: TEST_UNCACHED or
 * TEST_CACHED. */
void TestMemory_lendFrom(uint32_t arena);

struct TestCacheCall {
    const void *storage;
    unsigned int bytes;
    enum FM_CachesKind kind;
};
#define TEST_CACHE_CALLS 32
extern struct TestCacheCall test_cache_calls[TEST_CACHE_CALLS];
extern unsigned int test_cache_count;
/* How many recorded calls of kind cover [address, address + bytes). */
unsigned int TestCaches_calls(enum FM_CachesKind kind, const void *address, unsigned int bytes);

#endif
