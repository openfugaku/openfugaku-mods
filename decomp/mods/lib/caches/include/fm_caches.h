#ifndef FM_CACHES_H
#define FM_CACHES_H

/* Ownership transfers for memory this core uses through a data cache.
 *
 * A writer cleans its own cache before publishing to a device or another
 * core; a reader invalidates its own cache after the publication, before it
 * reads. Maintenance applies to the calling core only, and no operation
 * synchronizes execution with another core or a device. A range transfer is
 * by cache line. There is no whole-cache call: a walk writes back every dirty
 * line of the calling core, stock's and other tasks' too. FM_CACHES_MAY_WALK
 * lets a provider whose bulk mechanism is a coherent both-core routine
 * (X-Processor Pro, X-Processor 4) take it for a range at least its bulk
 * size; only sources built solely for those processors pass it, each listed
 * in lib/caches/whole-cache-allowlist.json. EXR II has no bulk mechanism. */

enum FM_CachesKind { FM_CACHES_CLEAN, FM_CACHES_INVALIDATE, FM_CACHES_CLEAN_INVALIDATE };

enum FM_CachesFlags {
    FM_CACHES_NONE = 0,
    FM_CACHES_MAY_WALK = 1u   /* XPP/XP4 only: the coherent bulk routine for a range at least bulk_bytes */
};

struct FM_CachesCapabilities {
    unsigned int line_bytes;   /* the provider's minimum data-cache line */
    unsigned int bulk_bytes;   /* a MAY_WALK range at least this large walks; 0 none */
    unsigned char walks;       /* a whole-cache walk is available */
    unsigned char claim;       /* exclusive whole-line claim is available */
    unsigned char code;        /* instruction-cache invalidation is available */
};

const struct FM_CachesCapabilities *FM_Caches_capabilities(void);

/* 1 done or a no-op (null storage, zero bytes), 0 refused (an invalid kind or
 * a bulk range this body cannot make). The storage must be the cached alias; the
 * uncached alias needs no maintenance. */
int FM_Caches_transfer(const void *storage, unsigned int bytes,
                       enum FM_CachesKind kind, enum FM_CachesFlags flags);

/* A range is whole data-cache lines: its start and its size are multiples of
 * the provider's line_bytes. Maintenance of part of a line cleans or discards
 * the rest of it too, which may be another agent's words: on EXR II, core 1
 * cleaning a line CPU0 shares wrote stale bytes over CPU0's (X19, X-E2S,
 * 2026-12-21). So on EXR II a range off whole lines is refused, never
 * rounded: the transfer or claim does nothing and returns 0, and
 * FM_Caches_refusal records it (each provider's policy, below). A size the
 * compiler knows is checked at build time. Give a buffer whole lines where it
 * is allocated (FM_CROSS_CORE, a reservation of
 * FM_CROSS_CORE_LINES(bytes) aligned to a line) and pass all of them. */
struct FM_CachesRefusal {
    unsigned int count;        /* ranges refused since boot */
    const void *storage;       /* the last one */
    unsigned int bytes;
    const void *caller;        /* its caller's return address */
};
extern volatile struct FM_CachesRefusal FM_Caches_refusal;
/* Each provider states what it does with a range off whole lines, in its own
 * include/target/fm_caches_lines.h as FM_CACHES_PARTIAL_LINES; caches.c does not build
 * without one.
 *
 * - REFUSED (EXR II): refused and recorded in FM_Caches_refusal, as above.
 *   Its two cores' L1 data caches are not coherent, so a partial line is the
 *   X19 lost update.
 * - ENCLOSED (X-Processor Pro, X-Processor 4, X-Processor 5): maintained as
 *   the lines that hold it, and recorded in FM_Caches_rounded so
 *   walkthroughs can list the call sites that still rely on it. These cores
 *   are coherent with each other; the DMA masters are not. A rounded
 *   invalidate cleans and invalidates a first or last line it holds only in
 *   part, so this core's dirty bytes of a neighbor in it reach memory instead
 *   of being discarded, and invalidates only the whole lines inside. That
 *   keeps the neighbor's data. It cannot keep DMA data in a line someone else
 *   dirties during the transfer, so a DMA buffer must still own its lines.
 *   These bodies move to REFUSED once their call sites are audited against
 *   their line size (ledger.md, X25). */
#define FM_CACHES_PARTIAL_REFUSED 0
#define FM_CACHES_PARTIAL_ENCLOSED 1
extern volatile struct FM_CachesRefusal FM_Caches_rounded;
/* The one exception, by name: a range of memory another owner lays out (the
 * stock still plane's rows, a stock decode or DMA buffer), whose edges cannot
 * be moved to a line, maintained as the lines that hold it. Its edge lines
 * also hold bytes beside the range, and the rule that keeps them safe is
 * enforced here rather than listed per call site:
 * - a clean writes back a line only when this core holds it dirty, which only
 *   this core's own stores make it, and writes what an eviction of that line
 *   could write at any moment; cleaning an edge line adds no lost update;
 * - an invalidate could discard this core's dirty bytes of the line's other
 *   owner, which no eviction does; so an enclosing INVALIDATE cleans and
 *   invalidates each line it holds only in part, and invalidates only the
 *   whole lines inside.
 * What remains is placement: no other core or device may write a line this
 * core also writes, enclosing or not (FM_CROSS_CORE and the core-1 storage
 * check, decomp/mods/CROSS_CORE.md). */
int FM_Caches_transferEnclosing(const void *storage, unsigned int bytes,
                                enum FM_CachesKind kind, enum FM_CachesFlags flags);
/* 1 when [storage, storage + bytes) is whole lines; otherwise records a
 * refusal and returns 0. For a range kept to be maintained later
 * (x70_core1_caches_register). */
int FM_Caches_wholeLines(const void *storage, unsigned int bytes);

/* Claim exclusive whole lines for cached CPU access; contents are undefined
 * and stale aliases retire. Returns the cached alias, or 0 when refused. */
void *FM_Caches_claim(void *storage, unsigned int bytes, enum FM_CachesFlags flags);

/* Invalidate the whole instruction cache after code was written through the
 * uncached alias or cleaned to memory. XPP broadcasts to both cores. 1 done,
 * 0 refused. */
int FM_Caches_invalidateCode(void);

/* The build-time half of the whole-line rule (above). */
#if defined(__GNUC__)
extern void FM_Caches_sizeNotWholeLines(void)
    __attribute__((error("cache maintenance of a constant size that is not whole 32-byte lines "
                         "(decomp/mods/lib/caches/include/fm_caches.h)")));
#define FM_CACHES_CHECK_SIZE(bytes) \
    ((__builtin_constant_p(bytes) && ((bytes) & 31u)) ? FM_Caches_sizeNotWholeLines() : (void)0)
#define FM_Caches_transfer(storage, bytes, kind, flags) \
    (FM_CACHES_CHECK_SIZE(bytes), (FM_Caches_transfer)((storage), (bytes), (kind), (flags)))
#define FM_Caches_claim(storage, bytes, flags) \
    (FM_CACHES_CHECK_SIZE(bytes), (FM_Caches_claim)((storage), (bytes), (flags)))
#endif
#endif
