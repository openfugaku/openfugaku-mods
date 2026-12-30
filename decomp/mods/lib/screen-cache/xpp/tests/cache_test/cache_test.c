/* Test mod for lib/screen-cache on the X-T20 (../../../README.md, "X-Processor Pro"): one
 * cache presented by cache_test_present, whose painter counts its calls. */
#include "x70mod.h"
#include "x70_screen_cache.h"

X70_SHARED struct x70_screen_cache cache_test_cache = { .storage = &x70_screen_cache_object_storage };
X70_SHARED volatile unsigned int cache_test_paints;
static void paint(void) { ++cache_test_paints; }

void cache_test_present(unsigned int revision)
{
    x70_screen_cache_begin();
    x70_screen_cache_present(&cache_test_cache, revision, 8, 16, 32, 24, paint);
    x70_screen_cache_end();
}
int cache_test_release(void) { return x70_screen_cache_release(&cache_test_cache); }
