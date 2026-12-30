/* FM_MemoryMap_describe over the host provider's synthetic short-descriptor
 * mapping. The first-level table sits at physical 0x00100000, second-level
 * tables after it.
 *
 *   VA 0x01000000  two write-back sections, identity, then a Non-cacheable one
 *   VA 0x01300000  a section of that Non-cacheable kind to PA 0x05000000
 *   VA 0x01400000  4 KiB pages, identity and write-back, with a hole of 16
 *                  faulting pages from 0x01410000 (the X-T3 shape at
 *                  0x0140..0x0160); then a write-back section at 0x01500000
 *   VA 0x02000000  a supersection to PA 0x21_2000_0000
 *   VA 0x03000000  two 64 KiB pages to PA 0x08000000 and 0x08010000
 *   VA 0x04000000  TEX 000 C 0 B 1: Device, or through the remap Normal
 *   VA 0x04100000  TEX 000 C 1 B 0: write-through, or through the remap
 *                  inner Non-cacheable and outer write-back
 *   VA 0x04200000  a read-only section
 *   VA 0x05000000  a second-level table outside physical memory
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "fm_memory_map.h"
#include "fm_memory_map_host.h"

#define BASE 0x00100000u
#define L2(index) (BASE + 0x4000u + (index) * 0x400u)
#define WORDS ((0x4000u + 4u * 0x400u) / 4u)

#define SECTION 2u
#define SECTION_RW (1u << 10)
#define SECTION_RO ((1u << 10) | (1u << 15))
#define C 8u
#define B 4u
#define SECTION_WRITE_BACK ((1u << 12) | C | B)
#define SECTION_UNCACHED (1u << 12)
#define PAGE_TABLE 1u
#define SMALL (2u | (1u << 4) | (1u << 6) | C | B)
#define LARGE (1u | (1u << 4) | (1u << 12) | C | B)

static uint32_t memory[WORDS];

static uint32_t *entry(uint32_t physical)
{
    assert(physical >= BASE && (physical - BASE) / 4u < WORDS);
    return &memory[(physical - BASE) / 4u];
}

static void first(uint32_t va, uint32_t descriptor)
{
    *entry(BASE + (va >> 20) * 4u) = descriptor;
}

static void build(void)
{
    uint32_t i;
    first(0x01000000u, 0x01000000u | SECTION | SECTION_RW | SECTION_WRITE_BACK);
    first(0x01100000u, 0x01100000u | SECTION | SECTION_RW | SECTION_WRITE_BACK);
    first(0x01200000u, 0x01200000u | SECTION | SECTION_RW | SECTION_UNCACHED);
    first(0x01300000u, 0x05000000u | SECTION | SECTION_RW | SECTION_UNCACHED);

    first(0x01400000u, L2(0) | PAGE_TABLE);
    for (i = 0; i < 256u; ++i)
        *entry(L2(0) + i * 4u) = i >= 16u && i < 32u ? 0u : (0x01400000u + i * 0x1000u) | SMALL;
    first(0x01500000u, 0x01500000u | SECTION | SECTION_RW | SECTION_WRITE_BACK);

    for (i = 0; i < 16u; ++i)
        first(0x02000000u + i * 0x00100000u,
              0x20000000u | (1u << 20) | (2u << 5) | (1u << 18) | SECTION | SECTION_RW | SECTION_WRITE_BACK);

    first(0x03000000u, L2(1) | PAGE_TABLE);
    for (i = 0; i < 32u; ++i)
        *entry(L2(1) + i * 4u) = (i < 16u ? 0x08000000u : 0x08010000u) | LARGE;

    first(0x04000000u, 0x04000000u | SECTION | SECTION_RW | B);
    first(0x04100000u, 0x04100000u | SECTION | SECTION_RW | C);
    first(0x04200000u, 0x04200000u | SECTION | SECTION_RO | SECTION_WRITE_BACK);

    first(0x05000000u, 0x7f000000u | PAGE_TABLE);
}

static struct FM_MemoryMapHost mapping = {
    .registers = {.sctlr = 1u, .ttbcr = 0, .ttbr0 = BASE, .dacr = 1u},
    .memory = memory,
    .base = BASE,
    .words = WORDS,
};

static const void *at(uint32_t va)
{
    return (const void *)(uintptr_t)va;
}

static struct FM_MemoryMapRun run(uint32_t va, unsigned int bytes)
{
    struct FM_MemoryMapRun out;
    assert(FM_MemoryMap_describe(at(va), bytes, &out));
    assert(out.bytes >= 1u && out.bytes <= bytes);
    return out;
}

static void mapped_write_back(struct FM_MemoryMapRun found, uint64_t physical, unsigned int bytes)
{
    assert(found.mapped && found.physical == physical && found.bytes == bytes);
    assert(found.normal && found.inner_cached && found.outer_cached && found.readable && found.writable);
}

static void refusals(void)
{
    struct FM_MemoryMapRun out;
    FM_MemoryMapHost_use(0);
    assert(!FM_MemoryMap_available());
    assert(!FM_MemoryMap_describe(at(0x01000000u), 16, &out));

    FM_MemoryMapHost_use(&mapping);
    assert(FM_MemoryMap_available());
    assert(!FM_MemoryMap_describe(at(0x01000000u), 0, &out));
    assert(!FM_MemoryMap_describe(at(0x01000000u), 16, 0));
    assert(!FM_MemoryMap_describe((const void *)(UINTPTR_MAX - 15u), 32, &out));

    /* A second-level table nothing can read makes the whole answer a refusal. */
    assert(!FM_MemoryMap_describe(at(0x05000000u), 16, &out));
    assert(!FM_MemoryMap_describe(at(0x04f00000u), 0x00200000u, &out));
}

static void sections(void)
{
    struct FM_MemoryMapRun found;
    /* Two sections with consecutive output and one kind are one run, which
     * ends where the cache policy changes. */
    mapped_write_back(run(0x01000000u, 0x00400000u), 0x01000000u, 0x00200000u);
    mapped_write_back(run(0x01080000u, 0x00100000u), 0x01080000u, 0x00100000u);
    found = run(0x01200000u, 0x00200000u);
    assert(found.mapped && found.physical == 0x01200000u && found.bytes == 0x00100000u);
    assert(found.normal && !found.inner_cached && !found.outer_cached);
    /* The same kind at a physical address that does not follow on. */
    found = run(0x01300000u, 0x00100000u);
    assert(found.physical == 0x05000000u && found.bytes == 0x00100000u && !found.inner_cached);

    found = run(0x04200000u, 0x00100000u);
    assert(found.mapped && found.readable && !found.writable && found.normal);
}

static void fault(void)
{
    struct FM_MemoryMapRun found = run(0x00000000u, 0x01000000u);
    assert(!found.mapped && !found.physical && found.bytes == 0x01000000u);
    assert(!found.normal && !found.readable && !found.writable);
    found = run(0xfffff000u, 0x1000u);
    assert(!found.mapped && found.bytes == 0x1000u);
}

static void page_table_hole(void)
{
    struct FM_MemoryMapRun found;
    /* From a section across the page table: write-back pages up to the hole. */
    found = run(0x01300000u, 0x00300000u);
    assert(found.bytes == 0x00100000u);
    mapped_write_back(run(0x01400000u, 0x00200000u), 0x01400000u, 0x00010000u);
    found = run(0x01410000u, 0x00200000u);
    assert(!found.mapped && found.bytes == 0x00010000u);
    found = run(0x01418000u, 0x4000u);
    assert(!found.mapped && found.bytes == 0x4000u);
    /* After the hole the pages run on into the following section. */
    mapped_write_back(run(0x01420000u, 0x00200000u), 0x01420000u, 0x001e0000u);
    mapped_write_back(run(0x01420000u, 0x00001001u), 0x01420000u, 0x00001001u);
}

static void large_mappings(void)
{
    mapped_write_back(run(0x02000000u, 0x02000000u), 0x2120000000ull, 0x01000000u);
    mapped_write_back(run(0x02abc000u, 0x00100000u), 0x2120abc000ull, 0x00100000u);
    mapped_write_back(run(0x03000000u, 0x00100000u), 0x08000000u, 0x00020000u);
    mapped_write_back(run(0x0300fff0u, 0x20u), 0x0800fff0u, 0x20u);
    assert(!run(0x03020000u, 0x1000u).mapped);
}

static void tex_remap(void)
{
    struct FM_MemoryMapRun found;
    found = run(0x04000000u, 0x00100000u);
    assert(found.mapped && !found.normal && !found.inner_cached && !found.outer_cached);
    found = run(0x04100000u, 0x00100000u);
    assert(found.normal && found.inner_cached && found.outer_cached);

    /* Remapped: index 1 (TEX[0] 0, C 0, B 1) Normal write-back; index 2
     * (C 1, B 0) Normal, inner Non-cacheable, outer write-back; index 7
     * (TEX 001, C, B: the write-back sections) Normal write-back. */
    mapping.registers.sctlr |= 1u << 28;
    mapping.registers.prrr = (2u << 2) | (2u << 4) | (2u << 14);
    mapping.registers.nmrr = (1u << 2) | (1u << 18) | (1u << 20) | (1u << 14) | (1u << 30);
    found = run(0x04000000u, 0x00100000u);
    assert(found.normal && found.inner_cached && found.outer_cached);
    found = run(0x04100000u, 0x00100000u);
    assert(found.normal && !found.inner_cached && found.outer_cached);
    mapped_write_back(run(0x01000000u, 0x00200000u), 0x01000000u, 0x00200000u);
    mapping.registers.sctlr &= ~(1u << 28);
    mapping.registers.prrr = mapping.registers.nmrr = 0;
}

static void long_descriptors(void)
{
    struct FM_MemoryMapRun out;
    mapping.registers.ttbcr = 1u << 31;
    assert(!FM_MemoryMap_available());
    assert(!FM_MemoryMap_describe(at(0x01000000u), 16, &out));
    mapping.registers.ttbcr = 0;
}

int main(void)
{
    build();
    refusals();
    sections();
    fault();
    page_table_hole();
    large_mappings();
    tex_remap();
    long_descriptors();
    puts("OK: memory-map contract over the host provider");
    return 0;
}
