#include <assert.h>
#include "../spill.h"

/* The X70 image that stopped at stage 30 placed the grain table in the
 * first spill and the row callback in the second. Model disjoint ranges
 * with an intervening uncached alias and an empty reservation. */
static unsigned calls;
static const unsigned int spans[] = {
    32, 96, 1024 + 96, 1024 + 128, 224, 224, 320, 416
};

int (FM_Caches_transfer)(const void *storage, unsigned int bytes,
                       enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    assert(calls < 2);
    assert((unsigned long)storage == (calls ? 320u : 32u));
    assert(bytes == (calls ? 96u : 64u));   /* whole lines: the linker pads each spill's bounds */
    ++calls;
    return 1;
}

int main(void)
{
    FM_Core1Caches_dropSpills(0, 0, 1024);
    FM_Core1Caches_dropSpills(spans, spans, 1024);
    assert(calls == 0);
    FM_Core1Caches_dropSpills(spans, spans + 2, 1024);
    assert(calls == 1);
    calls = 0;
    FM_Core1Caches_dropSpills(spans, spans + sizeof spans / sizeof *spans, 1024);
    assert(calls == 2);
    return 0;
}
