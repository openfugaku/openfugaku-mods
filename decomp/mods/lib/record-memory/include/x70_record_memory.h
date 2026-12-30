#ifndef X70_RECORD_MEMORY_H
#define X70_RECORD_MEMORY_H
struct x70_record_memory_extent { unsigned int start, end; };
struct x70_record_memory_limits {
    unsigned int minimum, maximum, excluded_count;
    const struct x70_record_memory_extent *excluded;
};
struct x70_record_memory {
    short code;
    unsigned short reserved;
    unsigned int group;
    void *entry;
    unsigned int selected, address, bytes;
};
/* Task context. 0 = acquired, 1 = no eligible free slot, 2 = unsupported
 * group, negative = invalid/stale ownership or release failure.
 * The stock descriptor, bitmap, semaphore and overlap registry all own the
 * reservation. Release before a capture-resource group-set transition.
 * This reserves one stock slot; contiguous slots can form a larger span. */
/* End of the body's canonical DRAM (0x20000000 or 0x40000000): the largest
 * limits.maximum a reservation accepts. */
extern const unsigned int x70_record_memory_dram_end;
int x70_record_memory_reserve(unsigned int group,
    const struct x70_record_memory_limits *limits, struct x70_record_memory *output);
int x70_record_memory_release(struct x70_record_memory *memory);
int x70_record_memory_check(const struct x70_record_memory *memory);
/* Validate a nonempty set from one group in one critical section and one
 * ledger traversal. Handles must have distinct codes, all from the same
 * selected resource set. No ownership or reservation state is changed. */
int x70_record_memory_check_many(const struct x70_record_memory *memory, unsigned int count);
#endif
