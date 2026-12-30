/* FM_MemoryMap_describe over the X-Processor 5 provider, with the MMU's
 * answers (PAR_EL1) made up here: two pages for each kind of memory. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "fm_memory_map.h"
#include "xp5/fm_translation.h"

#define FAULT 1u
#define OUTPUT(attribute, physical) ((uint64_t)(attribute) << 56 | (physical) | 0x800u /* a RES1 bit */ | 0x380u)

static unsigned int asked;

uint64_t FM_MemoryMapXp5_translate(uint64_t address, int write)
{
    const uint64_t page = address & ~0xfffull;
    ++asked;
    switch (address >> 13) {
    case 0x10: return OUTPUT(0xff, page);                         /* write-back, identity */
    case 0x11: return OUTPUT(0xff, page + 0x100000000ull);        /* write-back, elsewhere */
    case 0x12: return OUTPUT(0x44, page);                         /* Normal Non-cacheable */
    case 0x13: return OUTPUT(0x04, page);                         /* Device nGnRE */
    case 0x14: return write ? 0x81eu | FAULT : OUTPUT(0xff, page); /* read-only */
    case 0x15: return OUTPUT(0x4f, page);                         /* inner write-back, outer Non-cacheable */
    default: return 0x80eu | FAULT;
    }
}

static struct FM_MemoryMapRun run(uintptr_t address, unsigned int bytes)
{
    struct FM_MemoryMapRun out;
    assert(FM_MemoryMap_describe((const void *)address, bytes, &out));
    return out;
}

static void is(struct FM_MemoryMapRun run, uint64_t physical, unsigned int bytes, const char *kind)
{
    assert(run.physical == physical && run.bytes == bytes);
    assert(run.mapped == (kind[0] == 'm') && run.normal == (kind[1] == 'n'));
    assert(run.inner_cached == (kind[2] == 'i') && run.outer_cached == (kind[3] == 'o'));
    assert(run.readable == (kind[4] == 'r') && run.writable == (kind[5] == 'w'));
}

int main(void)
{
    assert(FM_MemoryMap_available());
    is(run(0x20000, 0x2000), 0x20000, 0x2000, "mniorw");
    is(run(0x20010, 0x20), 0x20010, 0x20, "mniorw");
    is(run(0x20ff0, 0x20), 0x20ff0, 0x20, "mniorw");
    /* A run ends where the physical addresses jump, the kind changes or the mapping ends. */
    is(run(0x20000, 0x10000), 0x20000, 0x2000, "mniorw");
    is(run(0x22004, 0x10000), 0x100022004ull, 0x1ffc, "mniorw");
    is(run(0x24000, 0x10000), 0x24000, 0x2000, "mn--rw");
    is(run(0x26000, 0x10000), 0x26000, 0x2000, "m---rw");
    is(run(0x28000, 0x10000), 0x28000, 0x2000, "mnior-");
    is(run(0x2a000, 0x10000), 0x2a000, 0x2000, "mni-rw");
    is(run(0x2c123, 0x5000), 0, 0x5000, "------");
    asked = 0;
    (void)run(0x20000, 0x2000);
    assert(asked == 4); /* a load and a store for each page, nothing twice */
    puts("memory-map xp5: OK");
    return 0;
}
