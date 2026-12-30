#if FM_CAPTURE_PROGRESS
#include "fm_trace_format.h"
#else
#define FM_TRACE_OBSERVE(name, a, b) ((void)0)
#endif
#include "fm_caches.h"
#include "target/fm_caches_provider.h"
#include "target/fm_caches_lines.h"
#if FM_CACHES_PARTIAL_LINES != FM_CACHES_PARTIAL_REFUSED && FM_CACHES_PARTIAL_LINES != FM_CACHES_PARTIAL_ENCLOSED
#error "the cache provider's fm_caches_lines.h states FM_CACHES_PARTIAL_LINES (fm_caches.h)"
#endif

/* The provider's own constant: a copy here would be a store on every call,
 * on either core, into a line other storage shares. */
const struct FM_CachesCapabilities *FM_Caches_capabilities(void)
{
    return FM_CachesProvider_capabilities();
}

/* Uncached shared storage (X70_SHARED's section): either core records a
 * refusal and either core, or the bug report, reads it without maintenance. */
#if defined(__APPLE__)
#define FM_CACHES_REFUSAL_PLACE_ __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_CACHES_REFUSAL_PLACE_ __attribute__((section(".x70mod.shared.fm_caches_refusal")))
#endif
volatile struct FM_CachesRefusal FM_Caches_refusal FM_CACHES_REFUSAL_PLACE_;
#if FM_CACHES_PARTIAL_LINES == FM_CACHES_PARTIAL_ENCLOSED
#if defined(__APPLE__)
#define FM_CACHES_ROUNDED_PLACE_ __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_CACHES_ROUNDED_PLACE_ __attribute__((section(".x70mod.shared.fm_caches_rounded")))
#endif
volatile struct FM_CachesRefusal FM_Caches_rounded FM_CACHES_ROUNDED_PLACE_;
#endif

/* The provider's bulk mechanism over the calling core's whole cache. Only a
 * provider whose walk is a coherent both-core routine advertises one
 * (X-Processor Pro and X-Processor 4); EXR II has none. */
static int walk(enum FM_CachesKind kind)
{
    /* No walk may discard another owner's dirty line. */
    if (kind == FM_CACHES_INVALIDATE) kind = FM_CACHES_CLEAN_INVALIDATE;
    FM_TRACE_OBSERVE(cache_begin, kind, 0);
    FM_CachesProvider_all(kind);
    FM_TRACE_OBSERVE(cache_end, kind, 0);
    return 1;
}

enum { WHOLE, ENCLOSING, CHECK };

/* The lines that hold [first, end) after an invalidate: a first or last line
 * held only in part is cleaned and invalidated, so this core's dirty bytes of
 * the line's other owner reach memory as an eviction would write them; only
 * the whole lines inside are invalidated (fm_caches.h). */
static void invalidateEnclosed(__UINTPTR_TYPE__ first, __UINTPTR_TYPE__ end, __UINTPTR_TYPE__ mask)
{
    __UINTPTR_TYPE__ inner = (first + mask) & ~mask, outer = end & ~mask;   /* the whole lines inside */
    __UINTPTR_TYPE__ low = first & ~mask, high = (end + mask) & ~mask;
    if (outer <= inner) {   /* no whole line inside: every line is an edge */
        FM_CachesProvider_range((const void *)low, (unsigned int)(high - low), FM_CACHES_CLEAN_INVALIDATE);
        return;
    }
    if (inner != low) FM_CachesProvider_range((const void *)low, (unsigned int)(inner - low), FM_CACHES_CLEAN_INVALIDATE);
    FM_CachesProvider_range((const void *)inner, (unsigned int)(outer - inner), FM_CACHES_INVALIDATE);
    if (high != outer) FM_CachesProvider_range((const void *)outer, (unsigned int)(high - outer), FM_CACHES_CLEAN_INVALIDATE);
}

#if FM_CACHES_PARTIAL_LINES == FM_CACHES_PARTIAL_ENCLOSED
/* Every range operation, out of line once. A range off whole lines is
 * maintained as the lines that hold it and recorded in FM_Caches_rounded
 * (this provider's policy, fm_caches.h), an invalidate's partial edge lines
 * cleaned first. CHECK only asks whether the range is whole lines. */
static __attribute__((noinline)) int maintain(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                                              enum FM_CachesFlags flags, unsigned int mode, const void *caller)
{
    const struct FM_CachesCapabilities *caps = FM_Caches_capabilities();
    __UINTPTR_TYPE__ mask = (caps->line_bytes ? caps->line_bytes : 1u) - 1u;
    __UINTPTR_TYPE__ first = (__UINTPTR_TYPE__)storage, end = first + bytes;
    if ((unsigned int)kind > FM_CACHES_CLEAN_INVALIDATE) return 0;
    if (!storage || !bytes) return 1;
    if ((first | end) & mask) {
        if (mode == CHECK) {
            FM_Caches_refusal.storage = storage;
            FM_Caches_refusal.bytes = bytes;
            FM_Caches_refusal.caller = caller;
            FM_Caches_refusal.count = FM_Caches_refusal.count + 1u;
            return 0;
        }
        if (mode != ENCLOSING) {
            FM_Caches_rounded.storage = storage;
            FM_Caches_rounded.bytes = bytes;
            FM_Caches_rounded.caller = caller;
            FM_Caches_rounded.count = FM_Caches_rounded.count + 1u;
        }
    }
    if (mode == CHECK) return 1;
    bytes = (unsigned int)(((end + mask) & ~mask) - (first & ~mask));
    if ((flags & FM_CACHES_MAY_WALK) && caps->bulk_bytes && bytes >= caps->bulk_bytes)
        return caps->walks && walk(kind);
    FM_TRACE_OBSERVE(cache_begin, kind, bytes);
    if (kind == FM_CACHES_INVALIDATE && ((first | end) & mask))
        invalidateEnclosed(first, end, mask);
    else
        FM_CachesProvider_range((const void *)(first & ~mask), bytes, kind);
    FM_TRACE_OBSERVE(cache_end, kind, bytes);
    return 1;
}
#else
/* Every range operation, out of line once. A range off whole lines
 * (fm_caches.h) is refused and recorded, never rounded, unless the caller
 * asked by name for the lines that enclose it (ENCLOSING), whose partial edge
 * lines an invalidate cleans first (invalidateEnclosed). CHECK only asks. */
static __attribute__((noinline)) int maintain(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                                              enum FM_CachesFlags flags, unsigned int mode, const void *caller)
{
    const struct FM_CachesCapabilities *caps = FM_Caches_capabilities();
    __UINTPTR_TYPE__ mask = (caps->line_bytes ? caps->line_bytes : 1u) - 1u;
    __UINTPTR_TYPE__ first = (__UINTPTR_TYPE__)storage, end = first + bytes;
    if ((unsigned int)kind > FM_CACHES_CLEAN_INVALIDATE) return 0;
    if (!storage || !bytes) return 1;
    if (mode != ENCLOSING && ((first | end) & mask)) {
        FM_Caches_refusal.storage = storage;
        FM_Caches_refusal.bytes = bytes;
        FM_Caches_refusal.caller = caller;
        FM_Caches_refusal.count = FM_Caches_refusal.count + 1u;
        return 0;
    }
    if (mode == CHECK) return 1;
    bytes = (unsigned int)(((end + mask) & ~mask) - (first & ~mask));
    if ((flags & FM_CACHES_MAY_WALK) && caps->bulk_bytes && bytes >= caps->bulk_bytes)
        return caps->walks && walk(kind);
    FM_TRACE_OBSERVE(cache_begin, kind, bytes);
    if (kind == FM_CACHES_INVALIDATE && ((first | end) & mask))
        invalidateEnclosed(first, end, mask);
    else
        FM_CachesProvider_range((const void *)(first & ~mask), bytes, kind);
    FM_TRACE_OBSERVE(cache_end, kind, bytes);
    return 1;
}
#endif

int FM_Caches_wholeLines(const void *storage, unsigned int bytes)
{
    return maintain(storage, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE, CHECK, __builtin_return_address(0));
}

int (FM_Caches_transfer)(const void *storage, unsigned int bytes,
                         enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    return maintain(storage, bytes, kind, flags, WHOLE, __builtin_return_address(0));
}

/* The lines that hold [storage, storage + bytes), edges included; an
 * invalidate cleans its partial edge lines first (fm_caches.h). */
int FM_Caches_transferEnclosing(const void *storage, unsigned int bytes,
                                enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    return maintain(storage, bytes, kind, flags, ENCLOSING, __builtin_return_address(0));
}

void *(FM_Caches_claim)(void *storage, unsigned int bytes, enum FM_CachesFlags flags)
{
    if (!storage || !FM_Caches_capabilities()->claim ||
        !maintain(storage, bytes, FM_CACHES_CLEAN_INVALIDATE, flags, WHOLE, __builtin_return_address(0)))
        return 0;
    return FM_CachesProvider_cached(storage);
}

int FM_Caches_invalidateCode(void)
{
    if (!FM_Caches_capabilities()->code) return 0;
    FM_CachesProvider_invalidateCode();
    return 1;
}
