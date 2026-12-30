/* The X70 arena's recording slot across stock's resource-set change
 * (record_current_apply_resource_kind): the slot is back before the set it was
 * leased from is gone, on the way to another set and on the way to none. */
#include "x70mod.h"
#include "../x70-110/reserve.c"
#include <assert.h>

int record_current_apply_resource_kind(const unsigned int *kind);
void record_current_reset_resource_slots(void);

enum { SLOT_BYTES = 0x100000 };
__typeof__(record_object_group_state) record_object_group_state;
static unsigned char *arena;
static int leased, orphaned, resets;
static void (*handlers[3])(void);

void host_hook_call(void *caller, void *callee, unsigned int occurrence, void (*handler)(void))
{
    assert(caller == (void *)record_current_apply_resource_kind);
    assert(callee == (void *)record_current_reset_resource_slots);
    assert(occurrence < 3 && !handlers[occurrence]);
    handlers[occurrence] = handler;
}

int x70_record_memory_reserve(unsigned int group, const struct x70_record_memory_limits *limits,
                              struct x70_record_memory *output)
{
    assert(group == MAIN_JPEG_GROUP && limits->minimum < limits->maximum && !output->code && !leased);
    *output = (struct x70_record_memory){.code = 1, .group = group, .bytes = SLOT_BYTES,
        .selected = (unsigned int)record_object_group_state.selected, .address = 0x08000000u | UNCACHED};
    leased = 1;
    return 0;
}

/* As lib/record-memory: a lease of another set is refused, and its record stays. */
int x70_record_memory_release(struct x70_record_memory *memory)
{
    if (!memory->code) return 0;
    if (memory->selected != (unsigned int)record_object_group_state.selected) return -2;
    leased = 0;
    return 0;
}

void *FM_MemoryRuntime_acquire(struct FM_MemoryRuntime *memory, unsigned int bytes, unsigned int alignment)
{
    (void)memory; (void)bytes; (void)alignment;
    return 0;
}
void FM_MemoryRuntime_release(struct FM_MemoryRuntime *memory, void *block) { (void)memory; (void)block; }

void x70_effect_arena_return(void)
{
    if (arena) x70_effect_arena_unreserve(arena);
    arena = 0;
}

void record_current_reset_resource_slots(void) { ++resets; }

/* Stock's own order: clear the resource slots, then change the set. */
int record_current_apply_resource_kind(const unsigned int *kind)
{
    unsigned int call = *kind == 0xff ? 2 : 1;
    if (handlers[call]) handlers[call]();
    else record_current_reset_resource_slots();
    orphaned += leased;
    record_object_group_state.selected = (int)*kind;
    return 0;
}

int main(void)
{
    static const unsigned int next[] = {1, 0xff};
    for (unsigned int i = 0; i < 2; ++i) {
        record_object_group_state.selected = 0;
        leased = resets = 0;
        arena = x70_effect_arena_reserve(X70_EFFECT_ARENA_BYTES);
        assert(arena && leased);
        record_current_apply_resource_kind(&next[i]);
        assert(resets == 1);
        assert(!orphaned && "the arena's slot outlived its resource set");
        assert(!arena && !leased);
        /* Nothing held: the change is stock's alone. */
        record_object_group_state.selected = 0;
        record_current_apply_resource_kind(&next[i]);
        assert(resets == 2 && !arena);
    }
    return 0;
}
