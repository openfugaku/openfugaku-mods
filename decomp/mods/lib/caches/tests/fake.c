#include "target/fm_caches_provider.h"

#include <stddef.h>

struct fake_calls {
    struct FM_CachesCapabilities capabilities;
    unsigned int ranges, alls, codes;
    enum FM_CachesKind kind;
    unsigned int bytes;
    const void *storage;
    struct { const void *storage; unsigned int bytes; enum FM_CachesKind kind; } log[8];   /* every range, in order */
} fake;

const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void)
{
    return &fake.capabilities;
}

void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    if (fake.ranges < sizeof fake.log / sizeof fake.log[0]) {
        fake.log[fake.ranges].storage = storage;
        fake.log[fake.ranges].bytes = bytes;
        fake.log[fake.ranges].kind = kind;
    }
    ++fake.ranges;
    fake.storage = storage;
    fake.bytes = bytes;
    fake.kind = kind;
}

void FM_CachesProvider_all(enum FM_CachesKind kind)
{
    ++fake.alls;
    fake.kind = kind;
}

void *FM_CachesProvider_cached(void *storage)
{
    return (char *)storage + 1;   /* a value the caller can tell from the input */
}

void FM_CachesProvider_invalidateCode(void)
{
    ++fake.codes;
}
