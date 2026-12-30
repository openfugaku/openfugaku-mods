/* Host caches provider stub for dsp-jobs/xp4 unit tests: records by-line
 * transfers; dsp-jobs never walks through lib/caches. */
#include <assert.h>

#include "fake_hw.h"
#include "support.h"
#include "target/fm_caches_provider.h"

struct TestCacheCall test_cache_calls[TEST_CACHE_CALLS];
unsigned int test_cache_count;

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    static const struct FM_CachesCapabilities capabilities = {.line_bytes = 64};
    return &capabilities;
}

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    assert(test_cache_count < TEST_CACHE_CALLS);
    test_cache_calls[test_cache_count++] = (struct TestCacheCall){storage, bytes, kind};
}

void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    (void)kind;
    assert(!"dsp-jobs/xp4 walks only through stock submit's routine");
}

void *FM_CachesProvider_cached(void *storage)
{
    return storage;
}

void FM_CachesProvider_invalidateCode(void)
{
}

unsigned int TestCaches_calls(enum FM_CachesKind kind, const void *address, unsigned int bytes)
{
    unsigned int i, found = 0;
    for (i = 0; i < test_cache_count; ++i)
        if (test_cache_calls[i].kind == kind && test_cache_calls[i].storage == address &&
            test_cache_calls[i].bytes == bytes)
            ++found;
    return found;
}
