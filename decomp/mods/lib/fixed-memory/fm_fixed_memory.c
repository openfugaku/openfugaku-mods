#include "api.h"
#include "x70mod.h"
#include "fm_fixed_memory.h"
#include "fixed_memory_target.generated.h"
#include "capture/reccont/record_object_list.h"
#include "fm_log.h"

extern unsigned char record_group_reservations[][26];

X70_SHARED struct FM_LoanWindow FM_fixedLoan;

static struct FM_FixedArena arena = {
    FM_FIXED_MEMORY_PHYSICAL, FM_FIXED_MEMORY_BYTES, 0,
};

const struct FM_FixedArena *FM_fixedArena(void)
{
    return &arena;
}

/* The descriptor-extent rule of record_memory.c's reservations: the larger of
 * the byte size and the raster rows, only for plain cached/uncached images. */
static unsigned int extent(const unsigned int *entry, unsigned int *start)
{
    unsigned int bytes = entry[2], rows;
    if (entry[0] != 0 || entry[1] >= 0x60000000U) return 0;
    *start = entry[1] & 0x3fffffffU;
    if (entry[3] && entry[5]) {
        if (entry[3] > 0x20000000U / entry[5]) return 0;
        rows = entry[3] * entry[5];
        if (rows > bytes) bytes = rows;
    }
    if (!bytes || (bytes & 3) || (*start & 3) || *start < 0x02000000U || *start >= 0x20000000U ||
        bytes > 0x20000000U - *start) return 0;
    return bytes;
}

/* Replaces dispatch_create_reserved_wait_object inside
 * record_select_object_group_set, after that group's bitmap row was cleared. */
static int claim_group(int handle, int count)
{
    unsigned int index, slot, low = FM_FIXED_MEMORY_PHYSICAL;
    unsigned int high = low + FM_FIXED_MEMORY_BYTES;
    int remaining = count, fault = 0;
    FM_fixedLoan.start = FM_FIXED_LOAN_START;
    FM_fixedLoan.end = low;
    if (FM_fixedLoan.active) {
        low = FM_FIXED_LOAN_START;
        __sync_fetch_and_add(&FM_fixedLoan.generation, 1);
    }
    for (index = 0x15; index <= 0x5d; index++) {
        struct record_object_group *group = record_object_group(index);
        if (group->handle != handle || record_canonical_object_group(index) != index) continue;
        for (slot = 0; slot < (unsigned int)group->count; slot++) {
            unsigned int address, bytes = extent((const unsigned int *)&group->entries[slot], &address);
            if (!bytes || address >= high || low >= address + bytes) continue;
            if (address < low || address + bytes > high) fault = 1;
            if (remaining <= 0) fault = 1;
            else if (--remaining == 0) fault = 1;
            record_group_reservations[index][slot >> 3] |= 0x80U >> (slot & 7);
        }
        break;
    }
    if (fault && arena.faults++ == 0)
        FM_Log_text("fixed arena: unplanned slot", (unsigned int)arena.faults);
    return dispatch_create_reserved_wait_object(handle, remaining > 0 ? (unsigned int)remaining : 0);
}

FM_HOOK_CALL(record_select_object_group_set, dispatch_create_reserved_wait_object, 1, claim_group);
