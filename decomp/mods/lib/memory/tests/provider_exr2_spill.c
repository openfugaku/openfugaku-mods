#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#include "target/fm_memory_provider.h"
#include "fm_memory_plan.h"

/* An image whose spill is split across two windows, the later one placed
 * below the first (an X-E2 image with its spill in the cache BSS window and
 * a located window). The provider must skip both windows: the guard leaves
 * their bytes alone and no reserve overlaps them. */

#define RAM_END 0x02568000u
static unsigned char *ram;

static const unsigned int spans[] = {
    0x00390000u, 0x005fa1acu, /* the mod region */
    0x02488000u, 0x025483b4u, /* spill window 0: BSS */
    0x025483c0u, 0x02567e54u, /* spill window 0: shared */
    0x01f50000u, 0x01f66000u, /* spill window 1, below window 0 */
};
const unsigned int *FM_MemoryHost_linked = spans;
unsigned int FM_MemoryHost_linkedCount = sizeof spans / sizeof spans[0] / 2u;

/* Planned places a correct build never writes, one in each linked window and
 * one across the region's end, then a free one. */
static struct fm_memory_place places[] = {
    {0x02500000u, 0x02501000u, 0}, {0x01f50000u, 0x01f51000u, 0}, {0x005fa000u, 0x005fb000u, 0},
    {0x01f70000u, 0x01f71000u, 0},
};

struct fm_memory_place *FM_MemoryHost_places(unsigned int *count)
{
    *count = sizeof places / sizeof places[0];
    return places;
}

volatile void *FM_MemoryHost_view(unsigned int address)
{
    assert(address < RAM_END);
    return ram + address;
}

static uint32_t word(unsigned int address)
{
    return *(uint32_t *)(ram + address);
}

static int inside_span(unsigned int start, unsigned int bytes)
{
    unsigned int i;
    for (i = 0; i < FM_MemoryHost_linkedCount; ++i)
        if (start < spans[2u * i + 1u] && spans[2u * i] < start + bytes) return 1;
    return 0;
}

int main(void)
{
    static const unsigned int owned[] = {0x02513a40u, 0x02560000u, 0x01f50010u, 0x01f65ffcu};
    struct FM_MemoryBlock block;
    unsigned int at, i, count = 0;

    ram = malloc(RAM_END);
    assert(ram);
    for (at = 0; at < RAM_END; ++at) ram[at] = 0xff;
    for (i = 0; i < sizeof owned / sizeof owned[0]; ++i)
        *(uint32_t *)(ram + owned[i]) = 0x1623b8u + i;

    assert(FM_Memory_providerGuard());
    for (i = 0; i < sizeof owned / sizeof owned[0]; ++i)
        assert(word(owned[i]) == 0x1623b8u + i);

    /* Take every free 64 KiB block; none may fall in a linked span. */
    while ((block = FM_Memory_providerReserve(0x10000, 64, FM_MEMORY_PRIVATE, 0)).address) {
        assert(!inside_span((unsigned int)(uintptr_t)block.address & 0x3fffffffu, block.bytes));
        ++count;
    }
    assert(count > 0);

    /* The image's own bytes are not lent even when the plan names them. */
    for (i = 0; i < 3u; ++i) {
        struct FM_MemoryPlanFaults faults;
        assert(!FM_Memory_providerReservePlanned(&places[i], 1, 4096, 32, FM_MEMORY_PRIVATE).address);
        assert(!places[i].held);
        FM_Memory_providerPlanFaults(&faults);
        assert(faults.count == i + 1u && faults.first == FM_MEMORY_PLAN_IMAGE);
        assert(faults.place == places[0].start && faults.holder == spans[2]);
    }
    block = FM_Memory_providerReservePlanned(&places[3], 1, 4096, 32, FM_MEMORY_PRIVATE);
    assert((uintptr_t)block.address == places[3].start);
    free(ram);
    return 0;
}
