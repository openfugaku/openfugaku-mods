#include "api.h"
#include "x70_record_memory.h"
#include "capture/reccont/record_object_list.h"
#include "gen/record_memory_target.generated.h"

/* Per-body layout of the stock image-resource manager (target fields, README):
 * group count, selectable resource sets, canonical bitmap row bytes and the
 * shared-bucket reference row (indexed by 1-based slot code). X70 1.10 and
 * its EXR II siblings: 94 groups, 10 sets, 26-byte rows, 201-entry rows;
 * X-T1 5.52: 96, 12, 60, 472. */
#define GROUP_COUNT RECORD_MEMORY_RECORD_GROUP_COUNT
#define GROUP_SETS RECORD_MEMORY_RECORD_GROUP_SETS
#define RESERVATION_BYTES RECORD_MEMORY_RECORD_GROUP_RESERVATION_BYTES
#define REFERENCE_ROW RECORD_MEMORY_RECORD_GROUP_REFERENCE_ROW
#define MAX_SLOTS ((int)REFERENCE_ROW - 1)
/* End of the canonical DRAM the resource manager addresses: 512 MiB on X70
 * 1.10 and its EXR II siblings, 1 GiB on X-T1 5.52 (stock entries reach
 * uncached 0x7f05aa00, e.g. group 34 set 0 slot 449). A stock record above it
 * must still be understood, or it would hide every free slot. */
#define DRAM_END RECORD_MEMORY_RECORD_DRAM_END
_Static_assert(DRAM_END == 0x20000000u || DRAM_END == 0x40000000u, "record DRAM end");
const unsigned int x70_record_memory_dram_end = DRAM_END;
_Static_assert(GROUP_COUNT > 0x13 && GROUP_SETS > 0 && REFERENCE_ROW > 1 &&
    RESERVATION_BYTES * 8 >= MAX_SLOTS && MAX_SLOTS < 0x8000, "record-group layout");

struct record_group_object_record {
    short frame; unsigned short reserved_2;
    unsigned int group, mode;
    short code; unsigned short reserved_e;
    unsigned int payload[7];
};
extern struct record_group_object_record record_group_object_records[512];
extern unsigned char record_group_reservations[];
extern unsigned short record_group_reference_counts[];
_Static_assert(sizeof(struct record_group_object_record) == 44, "stock overlap record");
_Static_assert(sizeof(struct x70_record_memory) == 24, "reservation handle");
/* Stock 01165954 operates on the 12-byte code/group/entry descriptor,
 * as its instruction loads at +0/+4/+8 establish. */
extern int release_descriptor(void *) __asm__("record_resolve_object_code");

static unsigned int extent(const unsigned int *entry, unsigned int *start)
{
    unsigned int bytes = entry[2], rows;
    if (entry[0] != 0 || entry[1] >= 0x40000000U + DRAM_END) return 0;
    *start = entry[1] & 0x3fffffffU;
    if (entry[3] && entry[5]) {
        if (entry[3] > DRAM_END / entry[5]) return 0;
        rows = entry[3] * entry[5];
        if (rows > bytes) bytes = rows;
    }
    if (!bytes || (bytes & 3) || (*start & 3) || *start < 0x02000000U || *start >= DRAM_END ||
        bytes > DRAM_END - *start) return 0;
    return bytes;
}
static int overlaps(unsigned int start, unsigned int bytes, unsigned int low, unsigned int high)
{
    return start < high && low < start + bytes;
}
static int permitted(unsigned int start, unsigned int bytes,
    const struct x70_record_memory_limits *limits)
{
    unsigned int index;
    if (start < limits->minimum || start + bytes > limits->maximum) return 0;
    for (index = 0; index < limits->excluded_count; index++)
        if (overlaps(start, bytes, limits->excluded[index].start, limits->excluded[index].end)) return 0;
    return 1;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_record_memory_reserve(unsigned int index,
    const struct x70_record_memory_limits *limits, struct x70_record_memory *output)
{
    struct record_object_group *group;
    struct record_group_object_record record;
    unsigned int selected, canonical, owner, slot, count, start, bytes, i, used, other, other_bytes;
    unsigned int *entry;
    int saved, status, handle, bucket;
    if (!limits || !output || output->code || index < 0x13 || index >= GROUP_COUNT ||
        limits->minimum >= limits->maximum || limits->maximum > DRAM_END ||
        limits->excluded_count > 128 || (limits->excluded_count && !limits->excluded)) return -1;
    selected = record_object_group_state.selected;
    if (selected >= GROUP_SETS) return 2;
    group = record_object_group(index);
    handle = group->handle; bucket = group->unknown_8;
    if (!handle || group->count <= 0 || group->count > MAX_SLOTS || !group->entries ||
        bucket < 0 || bucket > 14) return 2;
    canonical = record_canonical_object_group(index);
    if (canonical != index) return 2;
    if (bucket) {
        for (owner = 0; owner < index; owner++)
            if (record_object_group(owner)->unknown_8 == bucket) return 2;
    }
    /* Unlike the stock blocking allocator, never wait for a camera resource. */
    status = dispatch_wait_reserved_timed(handle, 0);
    if (status != 0) return 1;
    saved = dispatch_enter_nested_critical();
    status = 1;
    if (record_object_group_state.selected != selected || group->handle != handle) {
        status = -2; goto unlock;
    }
    for (used = 0; used < 511 && record_group_object_records[used].frame; used++) {}
    if (used == 511) { status = -3; goto unlock; }
    count = group->count;
    for (slot = 0; slot < count; slot++) {
        if (record_group_reservations[canonical * RESERVATION_BYTES + (slot >> 3)] & (0x80U >> (slot & 7)))
            continue;
        if (bucket && record_group_reference_counts[(bucket - 1) * REFERENCE_ROW + slot + 1]) continue;
        entry = (unsigned int *)&group->entries[slot];
        bytes = extent(entry, &start);
        if (!bytes || !permitted(start, bytes, limits)) continue;
        for (i = 0; i < used; i++) {
            if (record_group_object_records[i].payload[0] != 0) continue;
            other_bytes = extent(record_group_object_records[i].payload, &other);
            if (!other_bytes || overlaps(start, bytes, other, other + other_bytes)) break;
        }
        if (i != used) continue;
        record.frame = -1; record.reserved_2 = 0;
        record.group = index; record.mode = 0;
        record.code = slot + 1; record.reserved_e = 0;
        for (i = 0; i < 7; i++) record.payload[i] = entry[i];
        /* Publish the whole byte reservation, including image padding, to
         * stock's overlap checker; geometry could describe a smaller span. */
        record.payload[2] = bytes;
        record.payload[3] = record.payload[4] = record.payload[5] = 0;
        record_group_reservations[canonical * RESERVATION_BYTES + (slot >> 3)] |= 0x80U >> (slot & 7);
        if (bucket) record_group_reference_counts[(bucket - 1) * REFERENCE_ROW + slot + 1]++;
        record_append_group_object_record(&record);
        output->code = slot + 1; output->reserved = 0;
        output->group = index; output->entry = entry;
        output->selected = selected; output->address = start | 0x40000000U; output->bytes = bytes;
        status = 0; break;
    }
unlock:
    dispatch_leave_nested_critical(saved);
    if (status != 0 && dispatch_signal_reserved_wait(handle) != 0) return -4;
    return status;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_record_memory_check(const struct x70_record_memory *memory)
{
    unsigned int i;
    struct record_group_object_record *record;
    int saved, found = 0;
    if (!memory || !memory->code) return 0;
    if (record_object_group_state.selected != memory->selected) return -2;
    saved = dispatch_enter_nested_critical();
    for (i = 0; i < 512 && record_group_object_records[i].frame; i++) {
        record = &record_group_object_records[i];
        if (record->frame != -1 || record->group != memory->group || record->code != memory->code) continue;
        found = record->payload[0] == 0 &&
            (record->payload[1] & 0x3fffffffU) == (memory->address & 0x3fffffffU) &&
            record->payload[2] == memory->bytes &&
            record->payload[3] == 0 && record->payload[4] == 0 && record->payload[5] == 0;
        break;
    }
    dispatch_leave_nested_critical(saved);
    if (!found) return -5;
    return 0;
}
__attribute__((section(".text.x70mod_runtime")))
int x70_record_memory_check_many(const struct x70_record_memory *memory, unsigned int count)
{
    unsigned short slots[REFERENCE_ROW] = {0};
    unsigned int i, found = 0, group, selected;
    const struct x70_record_memory *item;
    const struct record_group_object_record *record;
    int saved, status = -5;
    if (!memory || !count || count > MAX_SLOTS) return -1;
    group = memory[0].group; selected = memory[0].selected;
    for (i = 0; i < count; i++) {
        item = &memory[i];
        if (item->code < 1 || item->code > MAX_SLOTS || slots[item->code] ||
            item->group != group || item->selected != selected) return -1;
        slots[item->code] = (unsigned short)(i + 1);
    }
    saved = dispatch_enter_nested_critical();
    if (record_object_group_state.selected != selected) { status = -2; goto unlock; }
    for (i = 0; i < 512 && record_group_object_records[i].frame; i++) {
        record = &record_group_object_records[i];
        if (record->frame != -1 || record->group != group ||
            record->code < 1 || record->code > MAX_SLOTS || !slots[record->code]) continue;
        if (slots[record->code] & 0x8000) goto unlock;
        item = &memory[slots[record->code] - 1];
        if (record->payload[0] != 0 ||
            (record->payload[1] & 0x3fffffffU) != (item->address & 0x3fffffffU) ||
            record->payload[2] != item->bytes || record->payload[3] ||
            record->payload[4] || record->payload[5]) goto unlock;
        /* More than one matching record is an inconsistent owner ledger. */
        slots[record->code] |= 0x8000;
        found++;
    }
    if (found == count) status = 0;
unlock:
    dispatch_leave_nested_critical(saved);
    return status;
}

__attribute__((section(".text.x70mod_runtime")))
int x70_record_memory_release(struct x70_record_memory *memory)
{
    int status = x70_record_memory_check(memory);
    if (status || !memory || !memory->code) return status;
    return release_descriptor(memory);
}
