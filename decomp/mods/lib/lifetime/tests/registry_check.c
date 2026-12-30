/* Repeated holds, releases and heap blocks reuse registry entries; a stale
 * handle never drops a later holder; a full registry refuses every kind of
 * claim without changing anything, counts the refusal and keeps working. */
#include <assert.h>
#include <stdlib.h>
#include "x70_lifetime.h"

void *x70_malloc(unsigned int bytes);
void x70_free(void *block);
void *FM_lifetime_heap_allocate(unsigned int bytes) { return malloc(bytes); }
void FM_lifetime_heap_free(void *block) { free(block); }

extern unsigned int FM_lifetime_peak, FM_lifetime_refused;

static int stop(void *context) { (void)context; return 0; }

static void full_registry_refuses(void)
{
    int held[8], i;                                    /* capacity is 8 */
    unsigned int word = 5;
    for (i = 0; i < 8; ++i) assert((held[i] = x70_lifetime_hold(stop, 0)) > 0);
    assert(FM_lifetime_peak == 8 && FM_lifetime_refused == 0);
    assert(x70_lifetime_hold(stop, 0) == X70_LIFETIME_FULL);
    assert(!x70_malloc(16));                           /* the block is freed again */
    assert(x70_stock_store(&word, 7) == X70_LIFETIME_FULL && word == 5);
    assert(FM_lifetime_refused == 3 && x70_lifetime_live() == 8);
    x70_lifetime_release(held[7]);
    assert((held[7] = x70_lifetime_hold(stop, 0)) > 0);
    for (i = 8; i--;) x70_lifetime_release(held[i]);
    assert(x70_lifetime_live() == 0 && FM_lifetime_peak == 8);
}

int main(void)
{
    int kept = x70_lifetime_hold(stop, 0), stale, current, cycle;
    void *block;
    assert(kept > 0);
    for (cycle = 0; cycle < 1000; ++cycle) {          /* capacity is 8 */
        int first = x70_lifetime_hold(stop, 0), second;
        assert(first > 0);
        block = x70_malloc(16);                       /* a block above the hold */
        assert(block);
        second = x70_lifetime_hold(stop, 0);
        assert(second > 0);
        x70_lifetime_release(first);                  /* below the top first */
        x70_free(block);
        x70_lifetime_release(second);
    }
    assert(x70_lifetime_live() == 1);

    stale = x70_lifetime_hold(stop, 0);
    x70_lifetime_release(stale);
    current = x70_lifetime_hold(stop, 0);
    x70_lifetime_release(stale);
    assert(x70_lifetime_live() == 2);
    block = x70_malloc(16);                           /* reuses a released entry */
    assert(block && x70_lifetime_held_in(block, 16) == 1);
    x70_lifetime_release(stale);
    assert(x70_lifetime_live() == 3);
    x70_free(block);
    x70_lifetime_release(current);
    x70_lifetime_release(kept);
    assert(x70_lifetime_live() == 0);
    full_registry_refuses();
    return 0;
}
