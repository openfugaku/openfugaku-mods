#include <string.h>
#include "x70mod.h"
#include "x70_record_memory.h"
#include "fm_memory_runtime.h"
#include "capture/reccont/record_object_list.h"
#include "../include/x70_effect_arena.h"

#define UNCACHED 0x40000000u
#define MAIN_JPEG_GROUP 34u

/* Banks 0 (still) and 1 (advanced filters) give the main JPEG 88 slots, so
 * one free slot holds the arena. Every other bank has at most stock's own
 * output buffers there (panorama, RAW CONVERSION, movie), so the arena comes
 * from the graphics pool, then the stock heap. */
static struct x70_record_memory lease;
static struct FM_MemoryRuntime runtime;

/* A release leaves the record as it was; clearing it frees the next reserve. */
static void release_slot(void)
{
    (void)x70_record_memory_release(&lease);
    memset(&lease, 0, sizeof lease);
}

static unsigned char *reserve_slot(unsigned int bytes)
{
    static const struct x70_record_memory_limits limits = {0x08000000u, 0x20000000u, 0, 0};
    unsigned int address;

    if (x70_record_memory_reserve(MAIN_JPEG_GROUP, &limits, &lease) != 0) {
        memset(&lease, 0, sizeof lease);
        return 0;
    }
    address = lease.address & ~UNCACHED;
    if (lease.bytes < bytes || (address & (X70_EFFECT_ARENA_LINE - 1))) {
        release_slot();
        return 0;
    }
    return (unsigned char *)address;
}

unsigned char *x70_effect_arena_reserve(unsigned int bytes)
{
    if (lease.code || runtime.block) return 0;
    if (record_object_group_state.selected == 0 || record_object_group_state.selected == 1)
        return reserve_slot(bytes);
    return FM_MemoryRuntime_acquire(&runtime, bytes, X70_EFFECT_ARENA_LINE);
}

void x70_effect_arena_unreserve(unsigned char *arena)
{
    if (lease.code) release_slot();
    if (runtime.block) FM_MemoryRuntime_release(&runtime, arena);
}

/* Stock changes the recording resource set (ADVANCED FILTER, MOTION PANORAMA
 * and movies, without leaving REC) by deleting every group's semaphore and
 * clearing its reservation row, but keeps the object records. The slot goes
 * back before that, while the set it came from still exists: a burst holds it
 * for its next frame (effect_arena.c), and stock reports an error for a record
 * it finds held at the change. A release under another set is refused, so the
 * record then stayed until the camera left playback. Both paths of the change,
 * to another set and to none, clear the resource slots first; the pictures of
 * the old set are done by then. */
extern int record_current_apply_resource_kind(const unsigned int *kind);
extern void record_current_reset_resource_slots(void);

static void resource_set_leaving(void)
{
    x70_effect_arena_return();
    record_current_reset_resource_slots();
}
FM_HOOK_CALL(record_current_apply_resource_kind, record_current_reset_resource_slots, 1, resource_set_leaving);
FM_HOOK_CALL(record_current_apply_resource_kind, record_current_reset_resource_slots, 2, resource_set_leaving);
