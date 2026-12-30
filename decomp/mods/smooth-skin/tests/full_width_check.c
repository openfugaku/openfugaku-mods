/* SMOOTH SKIN on the widest still of the bodies that share this chain, 6240 x 4160 on X-Processor 4 (X-T3, X-S10) and
 * 6000 x 4000 on X-Processor Pro (X-T20), through the still chain's own loop and the picture provider the camera uses. The pass must take the whole plane, ask for one piece of working memory that fits the
 * share of stock's heap kept for a shot, and give lib/smooth-skin's bytes. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "../still_pass.h"
#include "fm_stock_heap_reserve.h"
#include "x70_smooth_skin.h"
#include "xpp_still_picture.h"

#ifdef XPP_TARGET
enum { WIDTH = 6000, HEIGHT = 4000 };
#else
enum { WIDTH = 6240, HEIGHT = 4160 };
#endif
enum { STRIDE = 2 * WIDTH, STRIP_ROWS = 16 };
#define STOCK_LARGEST_SCREEN 720896u        /* CUSTOM white balance; the rest of the reserve is for a shot */

extern unsigned int smooth_skin_last_status, smooth_skin_last_width;
static unsigned int leases, held;

static bool checkpoint(void *context)
{
    (void)context;
    return true;
}

static void *acquire(void *context, FM_StillXppMemory kind, size_t bytes, size_t alignment)
{
    (void)context;
    assert(kind == FM_STILL_XPP_SCRATCH && bytes + alignment <= FM_STOCK_HEAP_RESERVE - STOCK_LARGEST_SCREEN);
    ++leases;
    ++held;
    return aligned_alloc(alignment, (bytes + alignment - 1) / alignment * alignment);
}

static void release(void *context, FM_StillXppMemory kind, void *storage, FM_StillOutcome outcome)
{
    (void)context;
    (void)kind;
    (void)outcome;
    --held;
    free(storage);
}

int main(void)
{
    static const FM_StillXppOps operations = {.acquire = acquire, .release = release, .checkpoint = checkpoint};
    static struct x70_smooth_skin_scratch whole;
    unsigned char *source = malloc((size_t)HEIGHT * STRIDE), *want = malloc((size_t)HEIGHT * STRIDE),
                  *got = malloc((size_t)HEIGHT * STRIDE);
    unsigned int noise = 1;
    assert(source && want && got);
    for (size_t i = 0; i < (size_t)HEIGHT * STRIDE; ++i) {
        noise = noise * 1103515245u + 12345u;
        source[i] = (unsigned char)(120 + (i / STRIDE + i % STRIDE / 8) % 64 + (noise >> 16) % 12);
    }

    for (int level = X70_SMOOTH_SKIN_WEAK; level <= X70_SMOOTH_SKIN_STRONG; ++level) {
        FM_StillEntry entry = {.pass = &FM_SmoothSkinStillPass, .owner = 1, .order = 180};
        FM_StillXppPicture picture = {
            .ops = &operations, .pixels = got, .stride = STRIDE, .width = WIDTH, .height = HEIGHT,
            .strip_rows = STRIP_ROWS, .native_packing = {0, 1, 2, 3},
        };
        FM_StillChain chain = {
            .provider = &FM_StillXppProvider, .self = &picture, .entries = &entry, .capacity = 1, .count = 1, .sealed = true,
        };
        const FM_StillShot shot = {
            .picture_id = 1, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG, .settings = &level,
        };
        const FM_StillDescription description = {
            .width = WIDTH, .height = HEIGHT, .saved = {0, 0, WIDTH, HEIGHT}, .saved_scale_q12 = 4096,
            .kept = {0, 0, WIDTH, HEIGHT},
        };
        FM_StillReceipt receipt = {0};

        memcpy(want, source, (size_t)HEIGHT * STRIDE);
        memcpy(got, source, (size_t)HEIGHT * STRIDE);
        assert(!x70_smooth_skin_apply(want, WIDTH, HEIGHT, STRIDE, level, &whole));
        assert(memcmp(want, source, (size_t)HEIGHT * STRIDE));
        leases = 0;
        assert(FM_StillXppOffer(&chain, &receipt, &shot, &description) == FM_STILL_APPLIED);
        assert(leases == 1 && !held && !smooth_skin_last_status && smooth_skin_last_width == WIDTH);
        assert(!memcmp(got, want, (size_t)HEIGHT * STRIDE));
    }
    free(source);
    free(want);
    free(got);
    return 0;
}
