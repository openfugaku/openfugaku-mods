/* Generic AArch64 mechanism: make checked stage-1 block or page entries EL1
 * writable for a bounded time. Only AP[2] (bit 7) changes. Every store is
 * followed by TLB maintenance for the mapped VA, broadcast to the inner
 * shareable domain so every core drops the read-only translation. */
#include "fm_block_write.h"

#define AP2 (1ull << 7)
#define TYPE_MASK 3ull
#define PAGE 4096ull

static void invalidate(unsigned long long va)
{
    __asm__ volatile("dsb ishst\n\ttlbi vae1is, %0\n\tdsb ish\n\tisb" :: "r"(va >> 12) : "memory");
}

static int translates_for_write(unsigned long long va)
{
    unsigned long long par;
    __asm__ volatile("at s1e1w, %1\n\tisb\n\tmrs %0, par_el1" : "=r"(par) : "r"(va) : "memory");
    return !(par & 1);
}

static int read_only_entry(const struct fm_block_entry *entry)
{
    unsigned long long type = entry->level == 3 ? 3 : 1;
    return entry->level >= 1 && entry->level <= 3 && (entry->expected & TYPE_MASK) == type
        && (entry->expected & AP2);
}

unsigned long long fm_block_write_value(unsigned long long descriptor)
{
    return descriptor & ~AP2;
}

int fm_block_writable(unsigned long long va, size_t size)
{
    unsigned long long end = va + size;
    if (!size || end < va)
        return 0;
    for (unsigned long long page = va & ~(PAGE - 1); page < end; page += PAGE)
        if (!translates_for_write(page))
            return 0;
    return 1;
}

/* A table is read at its physical address only where that address maps to
 * itself. */
static volatile unsigned long long *identity_table(unsigned long long physical)
{
    unsigned long long par;
    __asm__ volatile("at s1e1r, %1\n\tisb\n\tmrs %0, par_el1" : "=r"(par) : "r"(physical) : "memory");
    if ((par & 1) || (par & 0x0000fffffffff000ull) != (physical & ~(PAGE - 1)))
        return 0;
    return (volatile unsigned long long *)physical;
}

int fm_block_write_find(unsigned long long va, struct fm_block_entry *entry)
{
    unsigned long long root, control;
    __asm__ volatile("mrs %0, ttbr0_el1\n\tmrs %1, tcr_el1" : "=r"(root), "=r"(control));
    /* TG0 names the granule; only 4 KiB is walked. */
    if ((control >> 14) & 3)
        return FM_BLOCK_WALK_GRANULE;
    return fm_block_walk(root, 64 - (unsigned int)(control & 0x3f), va, identity_table, entry);
}

int fm_block_write_open(const struct fm_block_entry *entries, unsigned int count)
{
    for (unsigned int i = 0; i < count; i++)
        if (!read_only_entry(&entries[i]) || *entries[i].descriptor != entries[i].expected)
            return -1;
    for (unsigned int i = 0; i < count; i++)
        *entries[i].descriptor = fm_block_write_value(entries[i].expected);
    for (unsigned int i = 0; i < count; i++)
        invalidate(entries[i].va);
    return 0;
}

void fm_block_write_close(const struct fm_block_entry *entries, unsigned int count)
{
    unsigned char restored[count ? count : 1];
    for (unsigned int i = 0; i < count; i++) {
        volatile unsigned long long *slot = entries[i].descriptor;
        restored[i] = *slot == fm_block_write_value(entries[i].expected);
        if (restored[i])
            *slot = entries[i].expected;
    }
    for (unsigned int i = 0; i < count; i++)
        if (restored[i])
            invalidate(entries[i].va);
}
