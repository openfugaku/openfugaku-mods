/* One granule at a time: every descriptor kind, the TTBCR split, the
 * permission rules and both memory type schemes. Table words come from a
 * list of (physical, word) pairs; any other read fails. */
#include <assert.h>
#include <stdio.h>

#include "fm_short_descriptor.h"

struct Word {
    uint32_t physical;
    uint32_t word;
};

struct Memory {
    const struct Word *words;
    unsigned int count;
    unsigned int reads;
};

static int readWord(void *context, uint32_t physical, uint32_t *word)
{
    struct Memory *memory = context;
    unsigned int i;
    ++memory->reads;
    for (i = 0; i < memory->count; ++i)
        if (memory->words[i].physical == physical) {
            *word = memory->words[i].word;
            return 1;
        }
    return 0;
}

#define SCTLR_M 1u
#define SCTLR_TRE (1u << 28)
#define SCTLR_AFE (1u << 29)
#define CLIENT_0 1u                     /* DACR: domain 0 is a client */

/* Section fields: AP[1:0] 11:10, AP[2] 15, TEX 14:12, C 3, B 2, domain 8:5. */
#define SECTION 2u
#define SECTION_AP(ap) ((((ap) & 3u) << 10) | (((ap) & 4u) << 13))
#define SECTION_TEX(tex) ((tex) << 12)
#define SECTION_DOMAIN(domain) ((domain) << 5)
#define C 8u
#define B 4u
#define WRITE_BACK (SECTION_TEX(1) | C | B)

static struct FM_ShortDescriptorGranule granule(const struct FM_ShortDescriptorRegisters *registers, uint32_t va,
                                                const struct Word *words, unsigned int count)
{
    struct Memory memory = {words, count, 0};
    struct FM_ShortDescriptorGranule out;
    assert(FM_ShortDescriptor_granule(registers, va, readWord, &memory, &out));
    return out;
}

static struct FM_ShortDescriptorGranule section(uint32_t sctlr, uint32_t dacr, uint32_t descriptor)
{
    const struct FM_ShortDescriptorRegisters registers = {sctlr, 0, 0x4000u, 0, dacr, 0, 0};
    const struct Word words[] = {{0x4000u + (0x123u << 2), descriptor}};
    return granule(&registers, 0x12345678u, words, 1);
}

static void mmu_off_and_refusals(void)
{
    struct FM_ShortDescriptorRegisters registers = {0, 0, 0, 0, 0, 0, 0};
    struct FM_ShortDescriptorGranule out;
    struct Memory memory = {0, 0, 0};

    out = granule(&registers, 0x12345678u, 0, 0);
    assert(out.mapped && out.physical == 0x12345678u && out.bytes == 0x000ba988u);
    assert(!out.normal && !out.inner_cached && !out.outer_cached && out.readable && out.writable);

    registers.sctlr = SCTLR_M;
    registers.ttbcr = 1u << 31;                         /* long descriptors */
    assert(!FM_ShortDescriptor_granule(&registers, 0, readWord, &memory, &out));
    registers.ttbcr = 1u << 4;                          /* PD0: no TTBR0 walks */
    assert(!FM_ShortDescriptor_granule(&registers, 0, readWord, &memory, &out));
    registers.ttbcr = 0;                                /* the first-level word is unreadable */
    assert(!FM_ShortDescriptor_granule(&registers, 0, readWord, &memory, &out));
    assert(memory.reads == 1);
    assert(!FM_ShortDescriptor_granule(0, 0, readWord, &memory, &out));
    assert(!FM_ShortDescriptor_granule(&registers, 0, 0, &memory, &out));
    assert(!FM_ShortDescriptor_granule(&registers, 0, readWord, &memory, 0));
}

/* TTBCR.N = 2: the top quarter walks TTBR1's 16 KiB table, the rest TTBR0's
 * 4 KiB table. */
static void ttbcr_split(void)
{
    const struct FM_ShortDescriptorRegisters registers = {SCTLR_M, 2u, 0x8000u | 0x7fu, 0xc000u | 0x3fffu,
                                                          CLIENT_0, 0, 0};
    const struct Word words[] = {
        {0x8000u + (0x3ffu << 2), 0x3ff00000u | SECTION | SECTION_AP(1) | WRITE_BACK},
        {0xc000u + (0xfffu << 2), 0x7ff00000u | SECTION | SECTION_AP(1) | WRITE_BACK},
    };
    struct FM_ShortDescriptorRegisters disabled = registers;
    struct FM_ShortDescriptorGranule out;
    struct Memory memory = {words, 2, 0};

    out = granule(&registers, 0x3ff12345u, words, 2);
    assert(out.mapped && out.physical == 0x3ff12345u && out.bytes == 0x000edcbbu);
    out = granule(&registers, 0xfff00010u, words, 2);
    assert(out.mapped && out.physical == 0x7ff00010u);

    disabled.ttbcr |= 1u << 5;                          /* PD1 */
    assert(!FM_ShortDescriptor_granule(&disabled, 0xfff00010u, readWord, &memory, &out));
    assert(FM_ShortDescriptor_granule(&disabled, 0x3ff12345u, readWord, &memory, &out) && out.mapped);
}

static void kinds(void)
{
    const struct FM_ShortDescriptorRegisters registers = {SCTLR_M, 0, 0x4000u, 0, CLIENT_0, 0, 0};
    const uint32_t small = 2u | (1u << 4) | (1u << 6) | C | B;      /* AP 01, TEX 001, C, B */
    const uint32_t large = 1u | (1u << 4) | (1u << 12) | C | B;
    const struct Word words[] = {
        /* VA 0x01a00000, one of the 16 entries of the supersection at VA 0x01000000:
         * PA[39:36] 0x2, PA[35:32] 0x1, PA[31:24] 0x20. */
        {0x4000u + (0x01au << 2), 0x20000000u | (1u << 20) | (2u << 5) | (1u << 18) | SECTION | SECTION_AP(1) |
                                  WRITE_BACK},
        /* VA 0x02000000: a second-level table at 0x8000. */
        {0x4000u + (0x020u << 2), 0x8000u | 1u},
        {0x8000u + (0x00u << 2), 0x0a000000u | large},
        {0x8000u + (0x10u << 2), 0x0b000000u | 0x1000u | small},
        {0x8000u + (0x11u << 2), 0},
    };
    struct FM_ShortDescriptorGranule out;
    struct Memory memory = {words, 5, 0};

    out = granule(&registers, 0x01abcdefu, words, 5);
    assert(out.mapped && out.physical == 0x2120abcdefull && out.bytes == 0x00543211u);
    assert(out.normal && out.inner_cached && out.outer_cached && out.readable && out.writable);

    out = granule(&registers, 0x02000234u, words, 5);
    assert(out.mapped && out.physical == 0x0a000234u && out.bytes == 0x0000fdccu);
    assert(out.normal && out.inner_cached && out.readable && out.writable);

    out = granule(&registers, 0x02010010u, words, 5);
    assert(out.mapped && out.physical == 0x0b001010u && out.bytes == 0x00000ff0u);
    assert(out.normal && out.inner_cached && out.outer_cached);

    out = granule(&registers, 0x02011800u, words, 5);    /* a fault in the second level */
    assert(!out.mapped && !out.physical && out.bytes == 0x800u && !out.readable);

    out = granule(&registers, 0x0fe00004u, (const struct Word[]){{0x4000u + (0x0feu << 2), 0}}, 1);
    assert(!out.mapped && out.bytes == 0x000ffffcu);     /* a first-level fault */

    /* A second-level word that cannot be read leaves the tables unreadable. */
    assert(!FM_ShortDescriptor_granule(&registers, 0x02020000u, readWord, &memory, &out));
}

static void permissions(void)
{
    static const struct {
        uint32_t ap;
        uint8_t readable, writable;
    } plain[] = {{0, 0, 0}, {1, 1, 1}, {2, 1, 1}, {3, 1, 1}, {4, 0, 0}, {5, 1, 0}, {6, 1, 0}, {7, 1, 0}};
    struct FM_ShortDescriptorGranule out;
    unsigned int i;

    for (i = 0; i < sizeof plain / sizeof plain[0]; ++i) {
        out = section(SCTLR_M, CLIENT_0, SECTION | SECTION_AP(plain[i].ap) | WRITE_BACK);
        assert(out.mapped && out.readable == plain[i].readable && out.writable == plain[i].writable);
    }
    /* With SCTLR.AFE, AP[0] is the access flag and AP[2] alone denies writes. */
    out = section(SCTLR_M | SCTLR_AFE, CLIENT_0, SECTION | SECTION_AP(0) | WRITE_BACK);
    assert(out.mapped && !out.readable && !out.writable);
    out = section(SCTLR_M | SCTLR_AFE, CLIENT_0, SECTION | SECTION_AP(3) | WRITE_BACK);
    assert(out.readable && out.writable);
    out = section(SCTLR_M | SCTLR_AFE, CLIENT_0, SECTION | SECTION_AP(5) | WRITE_BACK);
    assert(out.readable && !out.writable);

    /* Domain 3: no access faults, a manager is not checked, 2 is reserved. */
    out = section(SCTLR_M, 0, SECTION | SECTION_DOMAIN(3) | SECTION_AP(1) | WRITE_BACK);
    assert(out.mapped && !out.readable && !out.writable);
    out = section(SCTLR_M, 3u << 6, SECTION | SECTION_DOMAIN(3) | SECTION_AP(0) | WRITE_BACK);
    assert(out.readable && out.writable);
    out = section(SCTLR_M, 2u << 6, SECTION | SECTION_DOMAIN(3) | SECTION_AP(1) | WRITE_BACK);
    assert(!out.readable && !out.writable);
}

static void memory_types(void)
{
    static const struct {
        uint32_t tex, cb;
        uint8_t normal, inner, outer;
    } plain[] = {
        {0, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 2, 1, 1, 1}, {0, 3, 1, 1, 1},
        {1, 0, 1, 0, 0}, {1, 1, 0, 0, 0}, {1, 2, 0, 0, 0}, {1, 3, 1, 1, 1},
        {2, 0, 0, 0, 0}, {2, 1, 0, 0, 0}, {3, 3, 0, 0, 0},
        {4, 0, 1, 0, 0}, {4, 1, 1, 1, 0}, {5, 0, 1, 0, 1}, {7, 2, 1, 1, 1},
    };
    struct FM_ShortDescriptorRegisters registers = {SCTLR_M | SCTLR_TRE, 0, 0x4000u, 0, CLIENT_0, 0, 0};
    struct FM_ShortDescriptorGranule out;
    struct Word word = {0x4000u + (0x123u << 2), 0};
    unsigned int i;

    for (i = 0; i < sizeof plain / sizeof plain[0]; ++i) {
        out = section(SCTLR_M, CLIENT_0, SECTION | SECTION_AP(1) | SECTION_TEX(plain[i].tex) | (plain[i].cb << 2));
        assert(out.normal == plain[i].normal && out.inner_cached == plain[i].inner &&
               out.outer_cached == plain[i].outer);
    }

    /* Remapped: TEX[0], C, B index PRRR and NMRR, and TEX[2:1] are ignored.
     * Index 5 is Normal, inner write-back and outer Non-cacheable; index 6
     * is Device; index 3 is reserved. */
    registers.prrr = (2u << 10) | (1u << 12) | (3u << 6);
    registers.nmrr = 1u << 10;
    word.word = 0x12300000u | SECTION | SECTION_AP(1) | SECTION_TEX(7) | B;
    out = granule(&registers, 0x12345678u, &word, 1);
    assert(out.normal && out.inner_cached && !out.outer_cached);
    word.word = 0x12300000u | SECTION | SECTION_AP(1) | SECTION_TEX(1) | C;
    out = granule(&registers, 0x12345678u, &word, 1);
    assert(!out.normal && !out.inner_cached && !out.outer_cached);
    word.word = 0x12300000u | SECTION | SECTION_AP(1) | C | B;
    out = granule(&registers, 0x12345678u, &word, 1);
    assert(!out.normal);
    /* Index 2: Normal, inner write-back no write-allocate, outer write-through. */
    registers.prrr = 2u << 4;
    registers.nmrr = (3u << 4) | (2u << 20);
    word.word = 0x12300000u | SECTION | SECTION_AP(1) | C;
    out = granule(&registers, 0x12345678u, &word, 1);
    assert(out.normal && out.inner_cached && out.outer_cached);
}

int main(void)
{
    mmu_off_and_refusals();
    ttbcr_split();
    kinds();
    permissions();
    memory_types();
    puts("OK: memory-map/short-descriptor");
    return 0;
}
