#include "fm_caches.h"
#include "target/fm_caches_provider.h"
#include "target/fm_caches_lines.h"   /* the provider under test's own statement */

#include <assert.h>
#include <stddef.h>

struct fake_calls {
    struct FM_CachesCapabilities capabilities;
    unsigned int ranges, alls, codes;
    enum FM_CachesKind kind;
    unsigned int bytes;
    const void *storage;
    struct { const void *storage; unsigned int bytes; enum FM_CachesKind kind; } log[8];
};
extern struct fake_calls fake;

/* Each provider's c-tests entry names the policy it must state. */
_Static_assert(FM_CACHES_PARTIAL_LINES == EXPECT_PARTIAL_LINES, "the provider's partial-line policy changed");

static int logged(unsigned int i, const void *storage, unsigned int bytes, enum FM_CachesKind kind)
{
    return fake.log[i].storage == storage && fake.log[i].bytes == bytes && fake.log[i].kind == kind;
}

static void reset(void)
{
    fake.ranges = fake.alls = fake.codes = 0;
    fake.kind = FM_CACHES_CLEAN;
    fake.bytes = 0;
    fake.storage = NULL;
}

int main(void)
{
    _Alignas(32) char storage[2048];
    const struct FM_CachesCapabilities *caps;

    fake.capabilities = (struct FM_CachesCapabilities){32u, 1024u, 1, 1, 1};
    caps = FM_Caches_capabilities();
    assert(caps->line_bytes == 32u && caps->bulk_bytes == 1024u && caps->walks && caps->claim && caps->code);

    reset();
    assert(FM_Caches_transfer(NULL, 32, FM_CACHES_CLEAN, FM_CACHES_NONE) == 1);
    assert(FM_Caches_transfer(storage, 0, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK) == 1);
    assert(!fake.ranges && !fake.alls);

    /* A transfer without MAY_WALK stays a line range, even at the bulk size. */
    assert(FM_Caches_transfer(storage, 1024, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && !fake.alls && fake.kind == FM_CACHES_INVALIDATE && fake.bytes == 1024);

    reset();
    assert(FM_Caches_transfer(storage, 1024, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK) == 1);
    assert(!fake.ranges && fake.alls == 1 && fake.kind == FM_CACHES_CLEAN);

    /* A walk never invalidates: it becomes clean+invalidate. */
    reset();
    assert(FM_Caches_transfer(storage, 4096, FM_CACHES_INVALIDATE, FM_CACHES_MAY_WALK) == 1);
    assert(fake.alls == 1 && fake.kind == FM_CACHES_CLEAN_INVALIDATE);

#if FM_CACHES_PARTIAL_LINES == FM_CACHES_PARTIAL_REFUSED
    /* A range off whole lines is refused and recorded, never rounded (X19): no
     * maintenance reaches a neighbor's part of a line. The sizes are not
     * constants here; a constant one fails to build. */
    {
        volatile unsigned int part = 20u, line = 32u;
        unsigned int before = FM_Caches_refusal.count;
        reset();
        assert(FM_Caches_transfer(storage, part, FM_CACHES_CLEAN, FM_CACHES_NONE) == 0);
        assert(FM_Caches_transfer(storage + 4, line, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 0);
        assert(FM_Caches_transfer(storage + 4, 4096u + part, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK) == 0);
        assert(FM_Caches_claim(storage + 4, line, FM_CACHES_NONE) == NULL);
        assert(!fake.ranges && !fake.alls);
        assert(FM_Caches_refusal.count == before + 4u && FM_Caches_refusal.storage == storage + 4 &&
               FM_Caches_refusal.bytes == 32u && FM_Caches_refusal.caller != NULL);
    }
#endif

    /* ota-update's SD read buffer as it was: 32-byte lines inside a heap
     * block, on a body whose lines are 64 bytes. 96 bytes from a 32-byte
     * offset into a 64-byte line: the first line is held in part. */
    {
        _Alignas(64) static char block[256];
        volatile unsigned int bytes = 96u;
        unsigned int refused = FM_Caches_refusal.count;
        fake.capabilities.line_bytes = 64u;
        reset();
#if FM_CACHES_PARTIAL_LINES == FM_CACHES_PARTIAL_REFUSED
        /* EXR II: refused and recorded, nothing maintained. */
        assert(FM_Caches_transfer(block + 32, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 0);
        assert(!fake.ranges && FM_Caches_refusal.count == refused + 1u &&
               FM_Caches_refusal.storage == block + 32 && FM_Caches_refusal.bytes == 96u);
#else
        /* The enclosing lines, the partial first line cleaned before it is
         * invalidated (a neighbor's dirty bytes in it reach memory), the whole
         * line inside only invalidated; recorded as rounded. */
        unsigned int rounded = FM_Caches_rounded.count;
        assert(FM_Caches_transfer(block + 32, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
        assert(fake.ranges == 2);
        assert(logged(0, block, 64u, FM_CACHES_CLEAN_INVALIDATE));
        assert(logged(1, block + 64, 64u, FM_CACHES_INVALIDATE));
        assert(FM_Caches_rounded.count == rounded + 1u && FM_Caches_rounded.storage == block + 32 &&
               FM_Caches_rounded.bytes == 96u && FM_Caches_rounded.caller != NULL);
        assert(FM_Caches_refusal.count == refused);

        /* Both edges partial, and a range inside one line. */
        reset();
        assert(FM_Caches_transfer(block + 32, bytes + 32u, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
        assert(fake.ranges == 3 && logged(0, block, 64u, FM_CACHES_CLEAN_INVALIDATE) &&
               logged(1, block + 64, 64u, FM_CACHES_INVALIDATE) &&
               logged(2, block + 128, 64u, FM_CACHES_CLEAN_INVALIDATE));
        reset();
        assert(FM_Caches_transfer(block + 8, bytes - 80u, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
        assert(fake.ranges == 1 && logged(0, block, 64u, FM_CACHES_CLEAN_INVALIDATE));

        /* A clean or clean+invalidate covers the enclosing lines unchanged,
         * and a claim of part of a line takes the lines that hold it. */
        reset();
        assert(FM_Caches_transfer(block + 32, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE) == 1);
        assert(fake.ranges == 1 && logged(0, block, 128u, FM_CACHES_CLEAN));
        reset();
        assert(FM_Caches_claim(block + 32, bytes, FM_CACHES_NONE) == block + 33);
        assert(fake.ranges == 1 && logged(0, block, 128u, FM_CACHES_CLEAN_INVALIDATE));
        assert(FM_Caches_rounded.count == rounded + 5u);

        /* Whole lines are not recorded; asking still answers literally. */
        reset();
        assert(FM_Caches_transfer(block + 64, 128u, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
        assert(fake.ranges == 1 && logged(0, block + 64, 128u, FM_CACHES_INVALIDATE));
        assert(FM_Caches_rounded.count == rounded + 5u);
        assert(FM_Caches_wholeLines(block + 32, bytes) == 0 && FM_Caches_refusal.count == refused + 1u);
#endif
        fake.capabilities.line_bytes = 32u;
    }

    /* An enclosing range maintains the lines that hold it. An invalidate of
     * it never discards a line it holds only in part: each partial edge line
     * is cleaned and invalidated (its other bytes may be another owner's
     * dirty words), and only the whole lines inside are invalidated. */
    reset();
    assert(FM_Caches_transferEnclosing(storage + 16, 96, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 3 && logged(0, storage, 32, FM_CACHES_CLEAN_INVALIDATE) &&
           logged(1, storage + 32, 64, FM_CACHES_INVALIDATE) && logged(2, storage + 96, 32, FM_CACHES_CLEAN_INVALIDATE));
    reset();   /* only the first line partial */
    assert(FM_Caches_transferEnclosing(storage + 16, 80, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 2 && logged(0, storage, 32, FM_CACHES_CLEAN_INVALIDATE) &&
           logged(1, storage + 32, 64, FM_CACHES_INVALIDATE));
    reset();   /* only the last line partial */
    assert(FM_Caches_transferEnclosing(storage, 70, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 2 && logged(0, storage, 64, FM_CACHES_INVALIDATE) &&
           logged(1, storage + 64, 32, FM_CACHES_CLEAN_INVALIDATE));
    reset();   /* no whole line inside: both lines are edges */
    assert(FM_Caches_transferEnclosing(storage + 8, 40, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && logged(0, storage, 64, FM_CACHES_CLEAN_INVALIDATE));
    reset();   /* inside one line */
    assert(FM_Caches_transferEnclosing(storage + 4, 8, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && logged(0, storage, 32, FM_CACHES_CLEAN_INVALIDATE));
    reset();   /* whole lines: a plain invalidate */
    assert(FM_Caches_transferEnclosing(storage + 32, 64, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && logged(0, storage + 32, 64, FM_CACHES_INVALIDATE));
    reset();   /* a clean or clean+invalidate covers the enclosing lines in one range */
    assert(FM_Caches_transferEnclosing(storage + 16, 96, FM_CACHES_CLEAN, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && logged(0, storage, 128, FM_CACHES_CLEAN));
    reset();
    assert(FM_Caches_transferEnclosing(storage + 16, 96, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1 && logged(0, storage, 128, FM_CACHES_CLEAN_INVALIDATE));
    {   /* never refused or recorded */
        unsigned int before = FM_Caches_refusal.count;
        reset();
        assert(FM_Caches_transferEnclosing(storage + 1, 1, FM_CACHES_INVALIDATE, FM_CACHES_NONE) == 1);
        assert(FM_Caches_refusal.count == before && logged(0, storage, 32, FM_CACHES_CLEAN_INVALIDATE));
    }

    /* A claim cleans and invalidates its lines and returns the cached alias. */
    reset();
    assert(FM_Caches_claim(storage, 64, FM_CACHES_NONE) == storage + 1);
    assert(fake.ranges == 1 && fake.kind == FM_CACHES_CLEAN_INVALIDATE);

    reset();
    assert(FM_Caches_invalidateCode() == 1 && fake.codes == 1);

    /* A body without a walk refuses the walk forms; the line forms still work. */
    reset();
    fake.capabilities.walks = 0;
    assert(FM_Caches_transfer(storage, 4096, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK) == 0);
    assert(!fake.ranges && !fake.alls);
    assert(FM_Caches_transfer(storage, 4096, FM_CACHES_CLEAN, FM_CACHES_NONE) == 1);
    assert(fake.ranges == 1);

    /* A body without a bulk size (EXR II) keeps every range by line, MAY_WALK or not. */
    reset();
    fake.capabilities.bulk_bytes = 0;
    assert(FM_Caches_transfer(storage, 4096, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK) == 1);
    assert(fake.ranges == 1 && !fake.alls);
    fake.capabilities.bulk_bytes = 1024u;

    /* A body without a claim or code operation refuses those calls. */
    reset();
    fake.capabilities.claim = 0;
    fake.capabilities.code = 0;
    assert(FM_Caches_claim(storage, 64, FM_CACHES_NONE) == 0);
    assert(!fake.ranges);
    assert(FM_Caches_invalidateCode() == 0 && !fake.codes);

    /* An invalid kind is refused before any provider call. */
    reset();
    assert(FM_Caches_transfer(storage, 64, (enum FM_CachesKind)9, FM_CACHES_NONE) == 0);
    assert(!fake.ranges);
    return 0;
}
