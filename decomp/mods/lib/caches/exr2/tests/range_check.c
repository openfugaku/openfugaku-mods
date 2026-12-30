#include "../../include/target/fm_caches_provider.h"

#include <assert.h>
#include <stdint.h>

static uintptr_t lines[8];
static unsigned int count, completions, operation, codes;

static void record(uintptr_t address, unsigned int kind)
{
    assert(!count || operation == kind);
    operation = kind;
    if (count < 8) lines[count] = address;
    ++count;
}

void FM_Caches_lineClean(uintptr_t address) { record(address, FM_CACHES_CLEAN); }
void FM_Caches_lineInvalidate(uintptr_t address) { record(address, FM_CACHES_INVALIDATE); }
void FM_Caches_lineCleanInvalidate(uintptr_t address) { record(address, FM_CACHES_CLEAN_INVALIDATE); }
void FM_Caches_lineComplete(void) { ++completions; }
void FM_Caches_codeInvalidate(void) { ++codes; }

static void reset(void) { count = completions = operation = 0; }

int main(void)
{
    /* A partial last line is included; an exact boundary excludes the next. */
    FM_CachesProvider_range((void *)0x4039001f, 34, FM_CACHES_CLEAN);
    assert(count == 3 && completions == 1 && operation == FM_CACHES_CLEAN);
    assert(lines[0] == 0x390000 && lines[1] == 0x390020 && lines[2] == 0x390040);
    reset();
    FM_CachesProvider_range((void *)0x390020, 32, FM_CACHES_INVALIDATE);
    assert(count == 1 && completions == 1 && operation == FM_CACHES_INVALIDATE && lines[0] == 0x390020);
    reset();
    assert(FM_CachesProvider_cached((void *)0x40390000) == (void *)0x390000);
    FM_CachesProvider_range((void *)0x40390000, 64, FM_CACHES_CLEAN_INVALIDATE);
    assert(count == 2 && completions == 1 && operation == FM_CACHES_CLEAN_INVALIDATE);
    assert(lines[0] == 0x390000 && lines[1] == 0x390020);
    reset();
    /* Never turn an empty or null range into a whole-cache op. */
    FM_CachesProvider_range((void *)0x390000, 0, FM_CACHES_CLEAN);
    FM_CachesProvider_range(0, 64, FM_CACHES_INVALIDATE);
    assert(count == 0 && completions == 0);
    reset();
    /* A line range never walks, at any size: a RAW+JPEG plane is all its lines. */
    FM_CachesProvider_range((void *)0x46aa47f0, 3264u * 9888u, FM_CACHES_CLEAN_INVALIDATE);
    assert(count == (0x46aa47f0u % 32u + 3264u * 9888u + 31u) / 32u && completions == 1 &&
           operation == FM_CACHES_CLEAN_INVALIDATE);
    reset();
    /* No whole-cache operation: none advertised, and the entry does nothing. */
    assert(!FM_CachesProvider_capabilities()->walks && !FM_CachesProvider_capabilities()->bulk_bytes);
    FM_CachesProvider_all(FM_CACHES_CLEAN_INVALIDATE);
    assert(count == 0 && completions == 0);
    FM_CachesProvider_invalidateCode();
    assert(codes == 1);
    return 0;
}
