#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_memory_canary.h"

/* A 1 KiB stand-in for camera RAM at 0x1f60010. */
#define BASE ((uintptr_t)0x1f60010u)
static uint32_t ram[256];

int main(void)
{
    struct FM_MemoryCanaryDamage damage = {0, 0, 0};
    uintptr_t end = BASE + sizeof ram;

    memset(ram, 0xff, sizeof ram);
    /* Words sit on 64-byte bounds: 0x1f60040 is the first above BASE, and
     * the last one ends inside the span. */
    assert(FM_MemoryCanary_fill(ram, BASE, end) == 16u);
    assert(ram[(0x1f60040u - BASE) / 4u] == FM_MemoryCanary_word(0x1f60040u));
    assert(ram[0] == 0xffffffffu);
    assert(FM_MemoryCanary_check(ram, BASE, end, &damage) == 16u);
    assert(!damage.words && !damage.first);

    /* A part checked alone agrees with the whole fill. */
    assert(FM_MemoryCanary_check((unsigned char *)ram + 0x70u, BASE + 0x70u, BASE + 0x200u,
                                 &damage) == 7u);
    assert(!damage.words);

    /* A store between words is not seen; a store on one is, and the lowest
     * damaged word is the one reported. */
    ram[(0x1f60044u - BASE) / 4u] = 0;
    ram[(0x1f60100u - BASE) / 4u] = 0x12345678u;
    ram[(0x1f60080u - BASE) / 4u] = FM_MemoryCanary_word(0x1f600c0u);
    assert(FM_MemoryCanary_check(ram, BASE, end, &damage) == 16u);
    assert(damage.words == 2u);
    assert(damage.first == 0x1f60080u && damage.found == FM_MemoryCanary_word(0x1f600c0u));

    /* Damage adds up across checks; an empty or too-short span reads nothing. */
    assert(FM_MemoryCanary_check(ram, BASE, end, &damage) == 16u && damage.words == 4u);
    assert(FM_MemoryCanary_check(ram, BASE, BASE, &damage) == 0u);
    assert(FM_MemoryCanary_fill((unsigned char *)ram + 0x30u, BASE + 0x30u, BASE + 0x32u) == 0u);
    return 0;
}
