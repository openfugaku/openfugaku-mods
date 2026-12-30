#ifndef FM_CACHES_PROVIDER_H
#define FM_CACHES_PROVIDER_H

#include "../fm_caches.h"

/* One generation's data-cache maintenance. The interface owns the kind and
 * walk policy; the provider owns the line, walk, alias and code operations.
 * A provider that cannot perform an operation leaves its capability false
 * and refuses the call. The capabilities pointer is never null. */
const struct FM_CachesCapabilities *FM_CachesProvider_capabilities(void);
void FM_CachesProvider_range(const void *storage, unsigned int bytes, enum FM_CachesKind kind);
void FM_CachesProvider_all(enum FM_CachesKind kind);
/* The cached alias of `storage` (the alias a claim returns). */
void *FM_CachesProvider_cached(void *storage);
void FM_CachesProvider_invalidateCode(void);

#endif
