#include <assert.h>
#include <stdint.h>
#include "../include/xpp_still_memory.h"

static void *views[2];
static unsigned int bindings[2];
static void bind_first(void *view) { views[0] = view; ++bindings[0]; }
static void bind_second(void *view) { views[1] = view; ++bindings[1]; }

int main(void)
{
    unsigned char storage[512] __attribute__((aligned(64)));
    FM_StillFeature first = {.table_bytes = 65, .lend_tables = bind_first};
    FM_StillFeature second = {.table_bytes = 17, .lend_tables = bind_second};
    const FM_StillFeature *passes[] = {&first, &second};
    struct FM_XppStillMemory memory;

    /* Both passes need private tables at the same time as shared walk scratch. */
    assert(!FM_XppStillMemory_layout(passes, 2, 3, 79, &memory));
    assert(memory.offsets[0] == 128 && memory.offsets[1] == 256 && memory.bytes == 273);
    FM_XppStillMemory_bind(passes, 2, 3, &memory, storage);
    assert(views[0] == storage + 128 && views[1] == storage + 256);
    assert(!((uintptr_t)views[0] & 63) && !((uintptr_t)views[1] & 63));
    /* The caller unbinds even when begin refuses or a later walk aborts. */
    FM_XppStillMemory_bind(passes, 2, 3, &memory, 0);
    assert(!views[0] && !views[1] && bindings[0] == 2 && bindings[1] == 2);

    /* An inactive effect contributes nothing and receives no lifecycle calls. */
    assert(!FM_XppStillMemory_layout(passes, 2, 2, 0, &memory));
    assert(memory.bytes == 17 && memory.offsets[1] == 0);
    FM_XppStillMemory_bind(passes, 2, 2, &memory, storage);
    FM_XppStillMemory_bind(passes, 2, 2, &memory, 0);
    assert(bindings[0] == 2 && bindings[1] == 4);
    assert(!FM_XppStillMemory_layout(passes, 2, 0, 0, &memory) && !memory.bytes);

    /* Invalid declarations and overflow refuse before any pointer is bound. */
    first.lend_tables = 0;
    assert(FM_XppStillMemory_layout(passes, 2, 1, 0, &memory) == -22);
    first.lend_tables = bind_first;
    first.table_bytes = UINT32_MAX;
    assert(FM_XppStillMemory_layout(passes, 2, 3, 0, &memory) == -22);
    assert(FM_XppStillMemory_layout(passes, 2, 1, UINT32_MAX, &memory) == -22);
    assert(FM_XppStillMemory_layout(passes, FM_XPP_STILL_MEMORY_PASSES + 1, 0, 0, &memory) == -22);
    assert(!views[0] && !views[1]);
    return 0;
}
