#include <assert.h>
#include <stddef.h>

#include "x70_screen_cache.h"
#include "fm_caches.h"

int x70_screen_cache_clean(const void *address, unsigned int bytes);

static int clean_calls;
static const void *last_clean_addr;
static unsigned int last_clean_bytes;
static int pref_changed;
static int draws;

int (FM_Caches_transfer)(const void *storage, unsigned int bytes,
                         enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(kind == FM_CACHES_CLEAN);
    assert(flags == FM_CACHES_NONE);
    ++clean_calls;
    last_clean_addr = storage;
    last_clean_bytes = bytes;
    return 1;
}

void fujimod_overlay_preference_changed(void)
{
    ++pref_changed;
}

static void fake_draw(void)
{
    ++draws;
}

int main(void)
{
    struct x70_screen_cache cache = {.storage = &x70_screen_cache_object_storage};
    unsigned int buf[16] = {0};

    assert(x70_screen_cache_mode == X70_SCREEN_CACHE_COPY);
    assert(x70_screen_cache_set_mode(X70_SCREEN_CACHE_OFF) == 0);
    assert(pref_changed == 1);
    x70_screen_cache_present(&cache, 1, 0, 0, 64, 32, fake_draw);
    assert(draws == 0);

    assert(x70_screen_cache_set_mode(X70_SCREEN_CACHE_COPY) == 0);
    assert(pref_changed == 2);
    assert(x70_screen_cache_set_mode((enum x70_screen_cache_mode)99) == -1);
    assert(pref_changed == 2);

    x70_screen_cache_present(&cache, 2, 10, 20, 64, 32, fake_draw);
    assert(draws == 1);
    assert(cache.valid == 1 && cache.ready == 1 && cache.revision == 2);
    assert(x70_screen_cache_release(&cache) == 0);
    assert(cache.valid == 0 && cache.ready == 0);

    assert(x70_screen_cache_clean(buf, sizeof(buf)) == 1);
    assert(clean_calls == 1 && last_clean_addr == buf && last_clean_bytes == sizeof(buf));
    return 0;
}
