#include <stddef.h>
#include <stdint.h>

#include "fm_allocators.h"
#include "private/offsetAllocator.h"
#include "upstream/tlsf/include/tlsf.h"
#include "upstream/tlsf/tlsf_control_functions.h"

#define NO_NODE 0xffffffffu

static int power_of_two(unsigned int value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

static uintptr_t offset_align_up(uintptr_t address, unsigned int alignment)
{
    return (address + alignment - 1) & ~(alignment - 1);
}

static unsigned int offset_bytes(const struct FM_OffsetAllocator *allocator,
                                 unsigned int units)
{
    return units << allocator->unit_shift;
}

unsigned int FM_OffsetAllocator_storageBytes(unsigned int max_allocations)
{
    if (max_allocations == 0 || !power_of_two(max_allocations))
        return 0;
    uint64_t table_entries = (uint64_t)max_allocations * 2;
    if (table_entries > 0xffffffffu)
        return 0;
    uint64_t entries_bytes = table_entries *
                             sizeof(struct FM_OffsetAllocatorEntry);
    size_t nodes_bytes = OffsetAllocator_GetRequiredBytes(max_allocations);
    uint64_t total = nodes_bytes + entries_bytes;
    return total <= 0xffffffffu ? (unsigned int)total : 0;
}

static unsigned int entry_hash(const struct FM_OffsetAllocator *allocator,
                               uintptr_t address)
{
    return (address * 2654435761u) & allocator->entry_mask;
}

static int find_entry(const struct FM_OffsetAllocator *allocator,
                      uintptr_t address, unsigned int *slot)
{
    unsigned int index = entry_hash(allocator, address);
    while (allocator->entries[index].node != NO_NODE) {
        if (allocator->entries[index].address == address) {
            *slot = index;
            return 0;
        }
        index = (index + 1) & allocator->entry_mask;
    }
    return -1;
}

static void insert_entry(struct FM_OffsetAllocator *allocator,
                         uintptr_t address, unsigned int node)
{
    unsigned int index = entry_hash(allocator, address);
    while (allocator->entries[index].node != NO_NODE)
        index = (index + 1) & allocator->entry_mask;
    allocator->entries[index].address = address;
    allocator->entries[index].node = node;
}

static void remove_entry(struct FM_OffsetAllocator *allocator, unsigned int index)
{
    allocator->entries[index].node = NO_NODE;
    unsigned int probe = (index + 1) & allocator->entry_mask;
    while (allocator->entries[probe].node != NO_NODE) {
        struct FM_OffsetAllocatorEntry entry = allocator->entries[probe];
        allocator->entries[probe].node = NO_NODE;
        insert_entry(allocator, entry.address, entry.node);
        probe = (probe + 1) & allocator->entry_mask;
    }
}

static unsigned int offset_allocation_bytes(struct FM_OffsetAllocator *allocator,
                                            const OffsetAllocatorAllocation *allocation)
{
    unsigned int units = OffsetAllocator_GetAllocationSize(allocator->allocator,
                                                          allocation);
    return offset_bytes(allocator, units);
}

int FM_OffsetAllocator_create(struct FM_OffsetAllocator *allocator, void *storage,
                              unsigned int max_allocations, uintptr_t base,
                              unsigned int bytes, unsigned int unit)
{
    if (!allocator || !storage || max_allocations == 0 ||
        !power_of_two(max_allocations) || !power_of_two(unit) ||
        bytes == 0 || bytes % unit != 0 || base % unit != 0 ||
        base > UINTPTR_MAX - bytes ||
        ((uintptr_t)storage & 3) != 0)
        return -1;

    unsigned int table_entries = max_allocations * 2;
    if (FM_OffsetAllocator_storageBytes(max_allocations) == 0)
        return -1;
    size_t nodes_bytes = OffsetAllocator_GetRequiredBytes(max_allocations);

    allocator->bytes = bytes;
    allocator->base = base;
    allocator->unit_shift = 31u - (unsigned int)__builtin_clz(unit);
    allocator->entry_mask = table_entries - 1;
    allocator->stats = (struct FM_AllocatorStats) { .bytes = bytes };
    allocator->allocator = OffsetAllocator_Create(bytes >> allocator->unit_shift,
        max_allocations,
        storage, nodes_bytes);
    if (!allocator->allocator)
        return -1;
    allocator->entries = (struct FM_OffsetAllocatorEntry *)
        ((unsigned char *)storage + nodes_bytes);
    for (unsigned int index = 0; index < table_entries; index++)
        allocator->entries[index].node = NO_NODE;
    allocator->stats.largest_free = bytes;
    allocator->stats.peak_used = 0;
    return 0;
}

uintptr_t FM_OffsetAllocator_allocate(struct FM_OffsetAllocator *allocator,
                                      unsigned int bytes, unsigned int alignment)
{
    if (!allocator || !allocator->allocator || bytes == 0 || alignment == 0 ||
        alignment > 4096 || !power_of_two(alignment) || bytes > allocator->bytes) {
        if (allocator)
            allocator->stats.failures++;
        return 0;
    }

    unsigned int unit = 1u << allocator->unit_shift;
    unsigned int units = (bytes + unit - 1) >> allocator->unit_shift;
    if (alignment > unit) {
        unsigned int extra = (alignment >> allocator->unit_shift) - 1;
        if (units > 0xffffffffu - extra) {
            allocator->stats.failures++;
            return 0;
        }
        units += extra;
    }

    OffsetAllocatorAllocation allocation;
    if (!OffsetAllocator_Allocate(allocator->allocator, units, &allocation)) {
        allocator->stats.failures++;
        return 0;
    }
    uintptr_t address = allocator->base + offset_bytes(allocator,
                                                       allocation.offset);
    address = offset_align_up(address, alignment);
    insert_entry(allocator, address, allocation.metadata);
    allocator->stats.live_allocations++;
    allocator->stats.used += offset_allocation_bytes(allocator, &allocation);
    if (allocator->stats.used > allocator->stats.peak_used)
        allocator->stats.peak_used = allocator->stats.used;
    return address;
}

int FM_OffsetAllocator_free(struct FM_OffsetAllocator *allocator, uintptr_t address)
{
    if (!allocator || !allocator->allocator)
        return -1;
    unsigned int slot;
    if (find_entry(allocator, address, &slot) != 0)
        return -1;
    /* Release identifies the node by metadata; the upstream offset field
     * takes no part. */
    OffsetAllocatorAllocation allocation = {
        .offset = (uint32_t)address,
        .metadata = allocator->entries[slot].node,
    };
    unsigned int used = offset_allocation_bytes(allocator, &allocation);
    remove_entry(allocator, slot);
    OffsetAllocator_Free(allocator->allocator, &allocation);
    allocator->stats.used -= used;
    allocator->stats.live_allocations--;
    return 0;
}

void FM_OffsetAllocator_stats(const struct FM_OffsetAllocator *allocator,
                              struct FM_AllocatorStats *stats)
{
    if (allocator && stats) {
        OffsetAllocatorStorageReport report;
        OffsetAllocator_GetStorageReport(allocator->allocator, &report);
        *stats = allocator->stats;
        stats->used = allocator->bytes - offset_bytes(allocator,
                                                       report.totalFreeSpace);
        stats->largest_free = offset_bytes(allocator,
                                           report.largestFreeRegion);
    }
}

int FM_TLSF_contains(const struct FM_TLSF *tlsf, uintptr_t address)
{
    return tlsf && tlsf->tlsf && address >= tlsf->base &&
        address - tlsf->base < tlsf->bytes;
}

static void *tlsf_address_pointer(const struct FM_TLSF *tlsf, uintptr_t address)
{
    return (unsigned char *)tlsf->tlsf + (address - tlsf->base);
}

static uintptr_t tlsf_pointer_address(const struct FM_TLSF *tlsf, const void *pointer)
{
    return tlsf->base + (uintptr_t)((const unsigned char *)pointer -
        (const unsigned char *)tlsf->tlsf);
}

static void *tlsf_pool(void *control)
{
    size_t control_bytes = tlsf_size(control);
    /* The control-size formula omits alignment of the flexible arrays.
     * Match the native pool's alignment guarantee at either pointer width:
     * nothing is omitted at 4-byte pointers, 12 bytes at 8-byte pointers. */
    control_bytes += 3 * (sizeof(void *) - ALIGN_SIZE);
    return (unsigned char *)control + control_bytes;
}

static unsigned int tlsf_largest_free(const control_t *control)
{
    unsigned int bitmap = control->fl_bitmap;
    unsigned int largest = 0;
    while (bitmap) {
        unsigned int fl = 31u - (unsigned int)__builtin_clz(bitmap);
        unsigned int sl_bitmap = control->sl_bitmap[fl];
        while (sl_bitmap) {
            unsigned int sl = 31u - (unsigned int)__builtin_clz(sl_bitmap);
            const block_header_t *block =
                control->blocks[fl * control->sl_index_count + sl];
            while (block != &control->block_null) {
                int mapped_fl, mapped_sl;
                mapping_insert((control_t *)control, block_size(block), &mapped_fl, &mapped_sl);
                if (mapped_fl == (int)fl && mapped_sl == (int)sl &&
                    (!fl || block_size(block) >= control->small_block_size) &&
                    block_size(block) > largest)
                    largest = (unsigned int)block_size(block);
                block = block->next_free;
            }
            sl_bitmap &= ~(1u << sl);
        }
        bitmap &= ~(1u << fl);
        if (largest) break;
    }
    return largest;
}

int FM_TLSF_create(struct FM_TLSF *tlsf, uintptr_t base, unsigned int bytes)
{
    if (!tlsf || bytes == 0 || base > UINTPTR_MAX - bytes)
        return -1;
    void *memory = (void *)base;
    if (!memory)
        return -1;
    tlsf_t control = tlsf_create(memory, bytes);
    if (!control)
        return -1;
    size_t control_bytes = (unsigned char *)tlsf_pool(control) - (unsigned char *)memory;
    if (control_bytes >= bytes ||
        !tlsf_add_pool(control, (unsigned char *)memory + control_bytes,
                       bytes - control_bytes))
        return -1;

    *tlsf = (struct FM_TLSF) {
        .tlsf = control,
        .base = base,
        .bytes = bytes,
        .stats = { .bytes = bytes },
    };
    return 0;
}

uintptr_t FM_TLSF_allocate(struct FM_TLSF *tlsf, unsigned int bytes,
                           unsigned int alignment)
{
    if (!tlsf || !tlsf->tlsf || bytes == 0 || bytes > tlsf->bytes ||
        alignment == 0 || alignment > 4096 || !power_of_two(alignment)) {
        if (tlsf)
            tlsf->stats.failures++;
        return 0;
    }
    if (alignment < 8) alignment = 8;
    void *pointer = tlsf_memalign(tlsf->tlsf, alignment, bytes);
    if (!pointer) {
        tlsf->stats.failures++;
        return 0;
    }
    uintptr_t address = tlsf_pointer_address(tlsf, pointer);
    if (address < tlsf->base || address - tlsf->base > tlsf->bytes - bytes ||
        (address & 7) != 0) {
        tlsf_free(tlsf->tlsf, pointer);
        tlsf->stats.failures++;
        return 0;
    }
    unsigned int used = tlsf_block_size(pointer);
    tlsf->stats.used += used;
    if (tlsf->stats.used > tlsf->stats.peak_used)
        tlsf->stats.peak_used = tlsf->stats.used;
    tlsf->stats.live_allocations++;
    return address;
}

int FM_TLSF_free(struct FM_TLSF *tlsf, uintptr_t address)
{
    if (!tlsf || !tlsf->tlsf || address < tlsf->base ||
        address - tlsf->base >= tlsf->bytes || (address & 7) != 0)
        return -1;
    void *pointer = tlsf_address_pointer(tlsf, address);
    unsigned int used = tlsf_block_size(pointer);
    tlsf_free(tlsf->tlsf, pointer);
    tlsf->stats.used -= used;
    tlsf->stats.live_allocations--;
    return 0;
}

void FM_TLSF_stats(const struct FM_TLSF *tlsf, struct FM_AllocatorStats *stats)
{
    if (tlsf && stats) {
        *stats = tlsf->stats;
        stats->largest_free = tlsf_largest_free(tlsf->tlsf);
    }
}
