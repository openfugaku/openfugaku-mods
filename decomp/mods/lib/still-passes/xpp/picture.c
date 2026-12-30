#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "xpp_still_picture.h"

static const FM_StillPacking canonical = {0, 1, 2, 3};

static void *allocate_state(void *self, size_t bytes, size_t alignment)
{
    FM_StillXppPicture *picture = self;
    return bytes <= sizeof(picture->state) && alignment <= 8 ? picture->state : NULL;
}

static void release_state(void *self, void *state)
{
    (void)self;
    (void)state;
}

static void *reserve(void *self, const FM_StillScratchSpec *spec, const size_t *sizes,
                     size_t count, size_t bands)
{
    FM_StillXppPicture *picture = self;
    size_t bytes, alignment;
    if (!FM_StillPlanScratch(spec, sizes, count, bands, 1, picture->slots, &bytes, &alignment))
        return NULL;
    return picture->ops->acquire(picture->context, FM_STILL_XPP_SCRATCH, bytes, alignment);
}

static void *slot(void *self, void *lease, size_t index, size_t band)
{
    const FM_StillXppPicture *picture = self;
    const FM_StillScratchSlot *entry = &picture->slots[index];
    return (uint8_t *)lease + entry->offset + entry->bytes * band;
}

static void release(void *self, void *lease, FM_StillOutcome outcome)
{
    const FM_StillXppPicture *picture = self;
    picture->ops->release(picture->context, FM_STILL_XPP_SCRATCH, lease, outcome);
}

static bool checkpoint(void *self)
{
    const FM_StillXppPicture *picture = self;
    return !picture->ops->checkpoint || picture->ops->checkpoint(picture->context);
}

static uint32_t band_rows(void *self, const FM_StillDescription *description)
{
    const FM_StillXppPicture *picture = self;
    (void)description;
    return picture->strip_rows;
}

static uint32_t next_frontier(void *self, uint32_t previous, uint32_t height)
{
    const FM_StillXppPicture *picture = self;
    uint32_t remaining = height - previous;
    return previous + (remaining < picture->strip_rows ? remaining : picture->strip_rows);
}

static bool walk(void *self, size_t bands, FM_StillWorkFn work, void *context)
{
    /* cpu_rows checks too, but only on the first walk over the rows. */
    for (size_t band = 0; band < bands; ++band)
        if (!checkpoint(self) || !work(context, band))
            return false;
    return true;
}

static void maintain(FM_StillXppPicture *picture, uint32_t first, uint32_t end, bool invalidate)
{
    if (picture->ops->maintain)
        picture->ops->maintain(picture->context, first, end, invalidate);
}

static bool cpu_rows(FM_StillXppPicture *picture, uint32_t end)
{
    while (picture->cpu_rows < end) {
        uint32_t next = next_frontier(picture, picture->cpu_rows, end);
        if (!checkpoint(picture))
            return false;
        maintain(picture, picture->cpu_rows, next, true);
        picture->cpu_rows = next;
    }
    return true;
}

static bool native_is_canonical(const FM_StillXppPicture *picture)
{
    const FM_StillPacking packing = picture->native_packing;
    return packing.y0 == 0 && packing.y1 == 1 && packing.cb == 2 && packing.cr == 3;
}

static bool repack(FM_StillXppPicture *picture, bool to_canonical)
{
    if (native_is_canonical(picture))
        return true;

    FM_StillPacking native = picture->native_packing;
    uint8_t components[] = {native.y0, native.y1, native.cb, native.cr};
    uint8_t indices[4];
    for (unsigned i = 0; i < 4; ++i)
        indices[to_canonical ? i : components[i]] = to_canonical ? components[i] : i;

    for (uint32_t first = 0; first < picture->height;) {
        uint32_t end = next_frontier(picture, first, picture->height);
        if (!checkpoint(picture) || !cpu_rows(picture, end))
            return false;
        for (uint32_t y = first; y < end; ++y) {
            uint8_t *row = picture->pixels + y * picture->stride;
            for (uint32_t x = 0; x < picture->width * 2; x += 4) {
                uint8_t *pair = row + x;
                uint8_t a = pair[indices[0]], b = pair[indices[1]];
                uint8_t c = pair[indices[2]], d = pair[indices[3]];
                pair[0] = a;
                pair[1] = b;
                pair[2] = c;
                pair[3] = d;
            }
        }
        if (!to_canonical)
            maintain(picture, first, end, false);
        first = end;
    }
    picture->rewritten = true;
    return true;
}

static bool begin(void *self, FM_StillAccess access, bool native)
{
    FM_StillXppPicture *picture = self;
    ++picture->walks;
    if (picture->canonical == native) {
        if (!repack(picture, !native))
            return false;
        picture->canonical = !native;
    }
    if (access != FM_STILL_READ_ORIGINAL)
        return true;

    /* Band callbacks can request both margins while writing the center rows. */
    size_t row_bytes = picture->width * 2;
    if (row_bytes > SIZE_MAX / picture->height)
        return false;
    uint8_t *copy = picture->ops->acquire(picture->context, FM_STILL_XPP_ORIGINAL,
                                         row_bytes * picture->height, 4);
    if (!copy)
        return false;
    for (uint32_t first = 0; first < picture->height;) {
        uint32_t end = next_frontier(picture, first, picture->height);
        if (!checkpoint(picture) || !cpu_rows(picture, end)) {
            picture->ops->release(picture->context, FM_STILL_XPP_ORIGINAL, copy, FM_STILL_STOPPED);
            return false;
        }
        for (uint32_t y = first; y < end; ++y)
            for (size_t x = 0; x < row_bytes; ++x)
                copy[y * row_bytes + x] = picture->pixels[y * picture->stride + x];
        first = end;
    }
    picture->original = copy;
    return true;
}

static bool open_view(void *self, size_t band, FM_StillReadView *read, FM_StillWriteView *write)
{
    FM_StillXppPicture *picture = self;
    (void)band;
    FM_StillRect rect = write ? write->rect : read->rect;
    if (!cpu_rows(picture, rect.y + rect.height))
        return false;
    if (picture->ops->view && !picture->ops->view(picture->context, true, write != NULL, !picture->canonical))
        return false;
    FM_StillPacking packing = picture->canonical ? canonical : picture->native_packing;
    if (read) {
        const uint8_t *start = picture->original ? picture->original : picture->pixels;
        read->stride = picture->original ? 2 * picture->width : picture->stride;
        read->pixels = start + read->rect.y * read->stride + 2 * read->rect.x;
        read->packing = packing;
    }
    if (write) {
        write->stride = picture->stride;
        write->pixels = picture->pixels + write->rect.y * write->stride + 2 * write->rect.x;
        write->packing = packing;
    }
    return true;
}

static bool close_view(void *self, size_t band, const FM_StillWriteView *written)
{
    FM_StillXppPicture *picture = self;
    (void)band;
    if (written && (!picture->canonical || native_is_canonical(picture)))
        maintain(picture, written->rect.y, written->rect.y + written->rect.height, false);
    return !picture->ops->view || picture->ops->view(picture->context, false, written != NULL, !picture->canonical);
}

static bool end(void *self, bool completed)
{
    FM_StillXppPicture *picture = self;
    if (picture->original) {
        picture->ops->release(picture->context, FM_STILL_XPP_ORIGINAL, picture->original,
                              completed ? FM_STILL_COMPLETED : FM_STILL_STOPPED);
        picture->original = NULL;
    }
    return true;
}

#define XPP_OPS \
    .allocate_state = allocate_state, .release_state = release_state, \
    .reserve_scratch = reserve, .scratch_slot = slot, .release_scratch = release, \
    .band_rows = band_rows, .walk = walk, .checkpoint = checkpoint, .next_frontier = next_frontier, \
    .begin = begin, .open = open_view, .close = close_view, .end = end, \
    .gather = FM_StillGather, .change_band = FM_StillChangeBands

const FM_StillProvider FM_StillXppProvider = {XPP_OPS};
const FM_StillProvider FM_StillXppConversionProvider = {.offers_raw_conversion = true, XPP_OPS};

static bool valid_packing(FM_StillPacking packing)
{
    if ((packing.y0 | packing.y1 | packing.cb | packing.cr) > 3)
        return false;
    return ((1u << packing.y0) | (1u << packing.y1) | (1u << packing.cb) |
            (1u << packing.cr)) == 15;
}

FM_StillResult FM_StillXppOffer(FM_StillChain *chain, FM_StillReceipt *receipt, const FM_StillShot *shot,
                               const FM_StillDescription *description)
{
    FM_StillXppPicture *picture = chain->self;
    if (receipt->result != FM_STILL_UNOFFERED)
        return receipt->result;
    if (!valid_packing(picture->native_packing)) {
        receipt->result = FM_STILL_WITHHELD;
        return receipt->result;
    }
    receipt->result = FM_STILL_RUNNING;
    FM_StillReceipt execution = {0};
    FM_StillResult result = FM_StillOffer(chain, &execution, shot, description);
    if ((result == FM_STILL_APPLIED || result == FM_STILL_UNCHANGED) && picture->canonical &&
        !repack(picture, false))
        result = FM_STILL_WITHHELD;
    receipt->result = result;
    return result;
}
