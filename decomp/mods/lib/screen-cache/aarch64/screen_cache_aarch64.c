/* AArch64 / XP5 platform support for lib/screen-cache.
 *
 * XP5 targets have no uncached RAM alias and no VGLIB readback path, so
 * ../no_retention.c runs painters directly into stock's OSD buffer. Mode
 * changes update x70_screen_cache_mode and notify the weak preference hook;
 * cache maintenance cleans by virtual address via lib/caches.
 */
#include "x70mod.h"
#include "x70_screen_cache.h"
#include "fm_caches.h"

extern void fujimod_overlay_preference_changed(void) __attribute__((weak));

int x70_screen_cache_set_mode(enum x70_screen_cache_mode mode)
{
    if ((unsigned int)mode > X70_SCREEN_CACHE_OFF)
        return -1;
    x70_screen_cache_mode = mode;
    if (fujimod_overlay_preference_changed)
        fujimod_overlay_preference_changed();
    return 0;
}

int x70_screen_cache_clean(const void *address, unsigned int bytes)
{
    return FM_Caches_transfer(address, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
}
