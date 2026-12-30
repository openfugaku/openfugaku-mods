/* Bounded EL1 write access to stage-1 read-only memory. README.md. */
#ifndef FM_BLOCK_WRITE_H
#define FM_BLOCK_WRITE_H

#include <stddef.h>

/* One stage-1 translation table entry: a level 1/2 block or a level 3 page.
 * The firmware's facts name its address, the read-only value it must hold
 * and a virtual address it maps. */
struct fm_block_entry {
    volatile unsigned long long *descriptor;
    unsigned long long expected;
    unsigned long long va;
    unsigned int level;
};

/* Why a walk found no entry (the negative results of the two calls below). */
enum {
    FM_BLOCK_WALK_OUTSIDE = -1,    /* va or the address size is not one this walk takes */
    FM_BLOCK_WALK_NO_TABLE = -2,   /* a table cannot be read where it lies */
    FM_BLOCK_WALK_UNMAPPED = -3,   /* a descriptor on the way maps nothing */
    FM_BLOCK_WALK_GRANULE = -4,    /* TTBR0_EL1 does not use 4 KiB pages */
};
/* The stage-1 entry that maps `va`, walked from the table at `root` that
 * translates `bits` bits of address with 4 KiB pages. `table` maps a table's
 * physical address to where it is read, or returns null. */
typedef volatile unsigned long long *(*fm_block_table_fn)(unsigned long long physical);
int fm_block_walk(unsigned long long root, unsigned int bits, unsigned long long va,
                  fm_block_table_fn table, struct fm_block_entry *entry);
/* Entries in a contiguous group (the contiguous hint covers 16 neighbors). */
#define FM_BLOCK_GROUP 16
/* The 16 entries of the contiguous group that `entry` (from a walk) belongs
 * to, or just `entry` when it is not in one. Returns how many were written
 * to `group`, which holds FM_BLOCK_GROUP. Every one is read as it is now. */
unsigned int fm_block_group(const struct fm_block_entry *entry, struct fm_block_entry *group);
/* fm_block_walk from TTBR0_EL1, for identity-mapped tables: the entry that
 * maps `va` on this core now, read-only or not. */
int fm_block_write_find(unsigned long long va, struct fm_block_entry *entry);

/* The EL1 read-write form of a read-only entry (AP[2] cleared). */
unsigned long long fm_block_write_value(unsigned long long descriptor);
/* Whether every page of [va, va + size) translates for an EL1 write now
 * (AT S1E1W; never faults). */
int fm_block_writable(unsigned long long va, size_t size);
/* Verify every entry holds its expected read-only value, then make each
 * writable. All entries change before any translation is invalidated, so a
 * contiguous group never holds two permissions in a translation. Returns -1 and changes nothing when any check fails. */
int fm_block_write_open(const struct fm_block_entry *entries, unsigned int count);
/* Restore every entry this library opened. */
void fm_block_write_close(const struct fm_block_entry *entries, unsigned int count);

#endif
