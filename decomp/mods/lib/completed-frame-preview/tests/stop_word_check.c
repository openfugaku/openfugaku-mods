#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>

#include "stop_word.h"

/* The loader stores 1 into FM_FramePreview_stop_requested while the drain
 * raises and lowers its own bit 2 on another core. The loader's request must
 * survive every drain step: bit 1 stays set until the loader takes it back.
 * With a separate load and store in the drain, a store of the loader that
 * lands between the two is overwritten. */
static uint32_t word;
static int done;

static void *drain(void *unused)
{
    (void)unused;
    while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
        FM_FramePreviewXp5_stopRaise(&word, 2u);
        FM_FramePreviewXp5_stopLower(&word, 2u);
    }
    return 0;
}

int main(void)
{
    /* Each helper alone. */
    FM_FramePreviewXp5_stopRaise(&word, 2u);
    assert(word == 2u);
    FM_FramePreviewXp5_stopRaise(&word, 1u);
    assert(word == 3u);
    FM_FramePreviewXp5_stopLower(&word, 2u);
    assert(word == 1u);   /* lowering the drain's bit keeps the loader's */
    FM_FramePreviewXp5_stopLower(&word, 1u);
    assert(word == 0u);

    /* Against a concurrent drain. */
    pthread_t thread;
    assert(pthread_create(&thread, 0, drain, 0) == 0);
    unsigned lost = 0;
    for (unsigned request = 0; request < 200000u; ++request) {
        __atomic_store_n(&word, 1u, __ATOMIC_RELEASE);   /* the loader's stop request */
        for (unsigned look = 0; look < 64u; ++look)
            if (!(__atomic_load_n(&word, __ATOMIC_ACQUIRE) & 1u)) {
                ++lost;
                break;
            }
        __atomic_fetch_and(&word, ~1u, __ATOMIC_ACQ_REL);
    }
    __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
    assert(pthread_join(thread, 0) == 0);
    if (lost)
        fprintf(stderr, "the drain overwrote %u of the loader's stop requests\n", lost);
    assert(lost == 0);
    return 0;
}
