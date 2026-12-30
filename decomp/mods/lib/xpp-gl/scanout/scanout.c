#include "fm_caches.h"
#if defined(__arm__)
#include "gen/xpp_gl_scanout_target.generated.h"
#endif
#include <stdint.h>

enum {
    FM_MODE_REC = 3,
    FM_SCANOUT_BACK_BASE = XPP_GL_SCANOUT_SCANOUT_BACK_BASE,
    FM_SCANOUT_BACK_END = XPP_GL_SCANOUT_SCANOUT_BACK_END,
    FM_SCANOUT_CACHE_CHUNK = 1024u * 1024u,
};
_Static_assert(FM_SCANOUT_BACK_END - FM_SCANOUT_BACK_BASE == XPP_GL_EVF_PAGE_WIDTH * XPP_GL_EVF_PAGE_HEIGHT * 4u,
               "page B must hold one full-resolution EVF frame");
_Static_assert(FM_SCANOUT_BACK_BASE % 64u == 0 && FM_SCANOUT_BACK_END % 64u == 0, "page B must own complete cache lines");

extern volatile unsigned char ui_mode;

/* REC and the unit-6 completion byte can arrive in either order. Once both
 * have been seen this boot, the lease can also be acquired from SET UP. */
int FM_xpp_scanout_boot_ready(void)
{
    static int ready;
    const volatile unsigned char *const completed =
        (const volatile unsigned char *)(uintptr_t)XPP_GL_SCANOUT_SCANOUT_BOOT_COMPLETION;
    if (__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) return 1;
    if (ui_mode != FM_MODE_REC || *completed != 1u) return 0;
    __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    return 1;
}

unsigned int FM_xpp_scanout_claim_back(void)
{
    /* Stay below the A7 helper's 2 MiB whole-cache cutoff. The copy engine
     * initializes the page as bands are exported. There are no CPU clears. */
    for (uintptr_t address = FM_SCANOUT_BACK_BASE; FM_SCANOUT_BACK_END - address >= FM_SCANOUT_CACHE_CHUNK;
         address += FM_SCANOUT_CACHE_CHUNK)
        FM_Caches_transfer((const void *)address, FM_SCANOUT_CACHE_CHUNK, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    const unsigned int tail = (FM_SCANOUT_BACK_END - FM_SCANOUT_BACK_BASE) % FM_SCANOUT_CACHE_CHUNK;
    if (tail)
        FM_Caches_transfer((const void *)(uintptr_t)(FM_SCANOUT_BACK_END - tail), tail, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    return FM_SCANOUT_BACK_BASE;
}
