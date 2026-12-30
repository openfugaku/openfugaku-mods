#include <assert.h>

#include "fm_block_write.h"

enum { TOP = 0x1000, MIDDLE = 0x2000, LAST = 0x3000 };
/* Stock's tables are page aligned; the group walk relies on that. */
static unsigned long long top[512] __attribute__((aligned(4096)));
static unsigned long long middle[512] __attribute__((aligned(4096)));
static unsigned long long last[512] __attribute__((aligned(4096)));

static volatile unsigned long long *table(unsigned long long physical)
{
    return physical == TOP ? top : physical == MIDDLE ? middle : physical == LAST ? last : 0;
}

int main(void)
{
    struct fm_block_entry entry;
    /* A 36-bit space starts at level 1. */
    top[0] = MIDDLE | 3;
    top[1] = 0x40000000ull | 0x681;          /* 1 GiB block */
    middle[14] = LAST | 3;                   /* 0x01c00000 */
    middle[1] = 0x00200000ull | 0x681;       /* 2 MiB block */
    last[0xb7] = 0x01cb7000ull | 0x683;      /* page of 0x01cb7ae0 */
    last[0xb8] = 0x01cb8000ull | 0x683 | (1ull << 52);

    assert(!fm_block_walk(TOP, 36, 0x01cb7ae0, table, &entry));
    assert(entry.descriptor == &last[0xb7] && entry.expected == last[0xb7] && entry.level == 3);
    assert(!fm_block_walk(TOP, 36, 0x00212345, table, &entry));
    assert(entry.descriptor == &middle[1] && entry.level == 2);
    assert(!fm_block_walk(TOP, 36, 0x40001000, table, &entry) && entry.level == 1);
    /* A contiguous group of 16 pages covers 0x01cb0000..0x01cbffff. */
    struct fm_block_entry group[FM_BLOCK_GROUP];
    for (unsigned int i = 0; i < FM_BLOCK_GROUP; ++i)
        last[0xb0 + i] = (0x01cb0000ull + 0x1000 * i) | 0x683 | (1ull << 52);
    assert(!fm_block_walk(TOP, 36, 0x01cb8170, table, &entry) && entry.descriptor == &last[0xb8]);
    assert(fm_block_group(&entry, group) == FM_BLOCK_GROUP);
    assert(group[0].descriptor == &last[0xb0] && group[0].va == 0x01cb0000);
    assert(group[15].descriptor == &last[0xbf] && group[15].va == 0x01cbf000);
    assert(!fm_block_walk(TOP, 36, 0x01cb7ae0, table, &entry));
    assert(fm_block_group(&entry, group) == FM_BLOCK_GROUP && group[7].descriptor == &last[0xb7]);
    assert(fm_block_walk(TOP, 36, 0x01cc0000, table, &entry) == FM_BLOCK_WALK_UNMAPPED);
    assert(fm_block_walk(TOP, 36, 1ull << 36, table, &entry) == FM_BLOCK_WALK_OUTSIDE);
    assert(fm_block_walk(0x9000, 36, 0x1000, table, &entry) == FM_BLOCK_WALK_NO_TABLE);
    return 0;
}
