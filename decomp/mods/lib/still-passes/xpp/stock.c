#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "xpp_still_offer.h"

#ifdef XPP_STILL_SCRATCH_ON_HEAP
extern void *malloc(size_t bytes);
extern void free(void *);
#endif

typedef struct {
    FM_StillXppStock *stock;
#ifdef XPP_STILL_SCRATCH_ON_HEAP
    void *blocks[2];
#endif
} StockRun;

static bool checkpoint(void *context)
{
    StockRun *run = context;
    return run->stock->check_slice() == 0;
}

static void maintain(void *context, uint32_t first, uint32_t end, bool invalidate)
{
    const StockRun *run = context;
    run->stock->maintain(run->stock->plane, first, end, invalidate);
}

static void *acquire(void *context, FM_StillXppMemory kind, size_t bytes, size_t alignment)
{
    StockRun *run = context;
#ifdef XPP_STILL_SCRATCH_ON_HEAP
    if (bytes > SIZE_MAX - (alignment - 1))
        return NULL;
    void *block = malloc(bytes + alignment - 1);
    if (!block)
        return NULL;
    run->blocks[kind] = block;
    return (void *)(((uintptr_t)block + alignment - 1) & ~(uintptr_t)(alignment - 1));
#else
    const FM_StillXppStock *stock = run->stock;
    if (kind == FM_STILL_XPP_SCRATCH && stock->arena && bytes <= stock->arena_bytes &&
        !((uintptr_t)stock->arena & (alignment - 1)))
        return stock->arena;
    return NULL;
#endif
}

static void release(void *context, FM_StillXppMemory kind, void *storage, FM_StillOutcome outcome)
{
    (void)storage;
    (void)outcome;
#ifdef XPP_STILL_SCRATCH_ON_HEAP
    StockRun *run = context;
    if (run->blocks[kind]) {
        free(run->blocks[kind]);
        run->blocks[kind] = NULL;
    }
#else
    (void)context;
    (void)kind;
#endif
}

FM_StillResult FM_StillXppRunStock(FM_StillXppStock *stock, FM_StillEntry *entry, const void *settings,
                                  const FM_StillShot *latched, bool supports_conversion,
                                  unsigned int *walks, volatile unsigned int *permuted)
{
    static const FM_StillXppOps operations = {
        .acquire = acquire, .release = release,
        .checkpoint = checkpoint, .maintain = maintain,
    };
    StockRun run = {.stock = stock};
    const struct xpp_still_plane *plane = stock->plane;
    unsigned int order = plane->order;
    FM_StillXppPicture picture = {
        .ops = &operations, .context = &run,
        .pixels = plane->base, .stride = plane->stride, .width = plane->width, .height = plane->height,
        .strip_rows = stock->strip_rows ? stock->strip_rows : 16,
        .native_packing = {order & 255u, order >> 8 & 255u, order >> 16 & 255u, order >> 24},
        .cpu_rows = *walks ? plane->height : 0,
    };
    FM_StillChain chain = {
        .provider = supports_conversion ? &FM_StillXppConversionProvider : &FM_StillXppProvider,
        .self = &picture, .entries = entry, .capacity = 1, .count = 1, .sealed = true,
    };
    FM_StillShot shot = *latched;
    shot.picture_id = (uintptr_t)plane->base;
    shot.settings = settings;
    const FM_StillDescription description = {
        .width = plane->width, .height = plane->height,
        .saved = {0, 0, plane->width, plane->height}, .saved_scale_q12 = 4096,
        .kept = {0, 0, plane->width, plane->height},
    };
    FM_StillReceipt receipt = {0};
    FM_StillResult result = FM_StillXppOffer(&chain, &receipt, &shot, &description);
    *walks += picture.walks;
    if (picture.rewritten)
        *permuted = 1;
    return result;
}
