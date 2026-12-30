#include "fm_short_descriptor.h"

#define SCTLR_M (1u << 0)
#define SCTLR_TRE (1u << 28)
#define SCTLR_AFE (1u << 29)
#define TTBCR_PD0 (1u << 4)
#define TTBCR_PD1 (1u << 5)
#define TTBCR_EAE (1u << 31)

#define SECTION_BYTES 0x00100000u
#define SUPERSECTION_BYTES 0x01000000u
#define LARGE_PAGE_BYTES 0x00010000u
#define SMALL_PAGE_BYTES 0x00001000u

/* What a descriptor says, before the registers interpret it. */
struct Descriptor {
    uint64_t physical;
    uint32_t bytes;
    uint32_t domain;
    uint32_t ap;                /* AP[2] in bit 2, AP[1:0] below it */
    uint32_t tex;
    uint32_t cb;                /* C in bit 1, B in bit 0 */
};

static uint32_t rest(uint32_t va, uint32_t granule)
{
    return granule - (va & (granule - 1u));
}

/* One level's cacheability field (NMRR, or TEX and C, B without remap):
 * 00 Non-cacheable, 01 write-back write-allocate, 10 write-through, 11
 * write-back no write-allocate. */
static uint8_t cached(uint32_t policy)
{
    return (policy & 3u) != 0;
}

/* Memory type from TEX, C and B (ARM DDI 0406C, B3.8.2 without remap, B3.8.3
 * with it). Reserved and IMPLEMENTATION DEFINED encodings are not Normal. */
static void memoryType(const struct FM_ShortDescriptorRegisters *registers, const struct Descriptor *found,
                       struct FM_ShortDescriptorGranule *out)
{
    uint32_t tex = found->tex, cb = found->cb;
    if (registers->sctlr & SCTLR_TRE) {
        uint32_t index = ((tex & 1u) << 2) | cb;
        if (((registers->prrr >> (2u * index)) & 3u) != 2u) return;
        out->normal = 1;
        out->inner_cached = cached(registers->nmrr >> (2u * index));
        out->outer_cached = cached(registers->nmrr >> (2u * index + 16u));
        return;
    }
    if (tex & 4u) {
        out->normal = 1;
        out->inner_cached = cached(cb);
        out->outer_cached = cached(tex);
    } else if (tex == 0u && (cb & 2u)) {
        /* Write-through or write-back, the same policy outer and inner. */
        out->normal = 1;
        out->inner_cached = out->outer_cached = 1;
    } else if (tex == 1u && cb == 0u) {
        out->normal = 1;
    } else if (tex == 1u && cb == 3u) {
        out->normal = 1;
        out->inner_cached = out->outer_cached = 1;
    }
}

/* Privileged permissions from the domain and AP bits (B3.7). A manager
 * domain is not checked; a client domain follows AP; any other domain value
 * faults. With SCTLR.AFE, AP[0] is the access flag. */
static void permissions(const struct FM_ShortDescriptorRegisters *registers, const struct Descriptor *found,
                        struct FM_ShortDescriptorGranule *out)
{
    uint32_t access = (registers->dacr >> (2u * found->domain)) & 3u, ap = found->ap;
    if (access == 3u) {
        out->readable = out->writable = 1;
        return;
    }
    if (access != 1u) return;
    if (registers->sctlr & SCTLR_AFE) {
        if (!(ap & 1u)) return;
        out->readable = 1;
        out->writable = !(ap & 4u);
        return;
    }
    out->readable = ap != 0u && ap != 4u;
    out->writable = ap >= 1u && ap <= 3u;
}

/* The second level for one page-table entry. 1 when found holds a page, 0
 * when the entry faults; -1 when the table word cannot be read. */
static int secondLevel(uint32_t first, uint32_t va, FM_ShortDescriptorRead read, void *context,
                       struct Descriptor *found)
{
    uint32_t second;
    if (!read(context, (first & 0xfffffc00u) | ((va >> 10) & 0x3fcu), &second)) return -1;
    found->domain = (first >> 5) & 15u;
    found->ap = ((second >> 4) & 3u) | ((second >> 7) & 4u);
    found->cb = (second >> 2) & 3u;
    if ((second & 3u) == 0u) {
        found->bytes = rest(va, SMALL_PAGE_BYTES);
        return 0;
    }
    if ((second & 3u) == 1u) {
        found->physical = (second & 0xffff0000u) | (va & 0x0000ffffu);
        found->bytes = rest(va, LARGE_PAGE_BYTES);
        found->tex = (second >> 12) & 7u;
    } else {
        found->physical = (second & 0xfffff000u) | (va & 0x00000fffu);
        found->bytes = rest(va, SMALL_PAGE_BYTES);
        found->tex = (second >> 6) & 7u;
    }
    return 1;
}

int FM_ShortDescriptor_granule(const struct FM_ShortDescriptorRegisters *registers, uint32_t va,
                               FM_ShortDescriptorRead read, void *context,
                               struct FM_ShortDescriptorGranule *out)
{
    struct FM_ShortDescriptorGranule granule = {0, 0, 0, 0, 0, 0, 0, 0};
    struct Descriptor found = {0, 0, 0, 0, 0, 0};
    uint32_t n, table, first;
    int upper, kind;
    if (!registers || !read || !out) return 0;
    if (!(registers->sctlr & SCTLR_M)) {
        granule.physical = va;
        granule.bytes = rest(va, SECTION_BYTES);
        granule.mapped = granule.readable = granule.writable = 1;
        *out = granule;
        return 1;
    }
    if (registers->ttbcr & TTBCR_EAE) return 0;
    /* TTBCR.N splits the space: addresses with any of the top N bits set walk
     * TTBR1's 16 KiB table, the rest TTBR0's table of 16 KiB >> N. */
    n = registers->ttbcr & 7u;
    upper = n != 0u && (va >> (32u - n)) != 0u;
    if (registers->ttbcr & (upper ? TTBCR_PD1 : TTBCR_PD0)) return 0;
    table = upper ? (registers->ttbr1 & 0xffffc000u) : (registers->ttbr0 & (0xffffffffu << (14u - n)));
    if (!read(context, table | ((va >> 18) & (upper ? 0x3ffcu : ((0x3fffu >> n) & ~3u))), &first)) return 0;

    kind = 1;
    if ((first & 3u) == 0u) {
        found.bytes = rest(va, SECTION_BYTES);
        kind = 0;
    } else if ((first & 3u) == 1u) {
        kind = secondLevel(first, va, read, context, &found);
        if (kind < 0) return 0;
    } else {
        /* Bit 0 of a section or supersection is PXN where it is implemented. */
        found.ap = ((first >> 10) & 3u) | ((first >> 13) & 4u);
        found.tex = (first >> 12) & 7u;
        found.cb = (first >> 2) & 3u;
        if (first & (1u << 18)) {
            /* Supersection: PA[31:24], PA[35:32] from bits 23:20 and
             * PA[39:36] from bits 8:5, in domain 0. */
            found.physical = (uint64_t)((first & 0xff000000u) | (va & 0x00ffffffu)) |
                             ((uint64_t)((first >> 20) & 15u) << 32) |
                             ((uint64_t)((first >> 5) & 15u) << 36);
            found.bytes = rest(va, SUPERSECTION_BYTES);
        } else {
            found.physical = (first & 0xfff00000u) | (va & 0x000fffffu);
            found.bytes = rest(va, SECTION_BYTES);
            found.domain = (first >> 5) & 15u;
        }
    }
    granule.bytes = found.bytes;
    if (kind) {
        granule.mapped = 1;
        granule.physical = found.physical;
        memoryType(registers, &found, &granule);
        permissions(registers, &found, &granule);
    }
    *out = granule;
    return 1;
}
