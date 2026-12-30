#include "dispatch.h"

/* Physical XP5 bootloaders leave CNTFRQ_EL0 at 0 while CNTVCT_EL0 runs near
 * 9.8 MHz (measured 9.866 MHz on X-T5 and 9.811 MHz on X-M5). Emulators
 * populate CNTFRQ_EL0 directly (e.g. 24 MHz or 1 GHz). */
enum { XP5_DEFAULT_COUNTER_HZ = 9800000u };

uint64_t FM_StillXP5ResolveFrequency(uint64_t architectural_hz)
{
    return architectural_hz ? architectural_hz : XP5_DEFAULT_COUNTER_HZ;
}

uint64_t FM_StillXP5Budget(uint64_t counter_hz, uint32_t milliseconds)
{
    return counter_hz <= UINT32_MAX ? counter_hz * milliseconds / 1000u : 0;
}

bool FM_StillXP5ShareDue(const FM_StillXP5Share *share, uint64_t now)
{
    return now - share->resumed >= share->slice;
}

void FM_StillXP5ShareResume(FM_StillXP5Share *share, uint64_t asleep, uint64_t now)
{
    share->lent += now - asleep;
    share->resumed = now;
}

uint64_t FM_StillXP5Worked(const FM_StillXP5Share *share, uint64_t start, uint64_t now)
{
    return now - start - share->lent;
}

bool FM_StillXP5MayGoOn(const FM_StillXP5Share *share, uint64_t start, uint64_t now, uint64_t budget, bool committed)
{
    return committed || FM_StillXP5Worked(share, start, now) < budget;
}

FM_StillXP5Qualification FM_StillXP5Qualify(const FM_StillXP5Layout *layout,
                                           const FM_StillXP5Frame *frame,
                                           FM_StillXP5Mapping *mapping)
{
    if (frame->primary_selector || frame->secondary_selector)
        return FM_STILL_XP5_SELECTORS;
    /* The stock format decoder ignores descriptor usage bits outside this mask. */
    if (!FM_StillXP5Packed422(frame->flags) || frame->second_plane)
        return FM_STILL_XP5_FLAGS;
    if (!frame->height || !frame->width_bytes || (frame->width_bytes & 3u) ||
        frame->stride < frame->width_bytes || (frame->stride & 3u) || (frame->plane & 3u))
        return FM_STILL_XP5_GEOMETRY;
    if (frame->plane < layout->window_start || frame->plane >= layout->window_end)
        return FM_STILL_XP5_BUFFER;

    const uint64_t mask = (uint64_t)layout->page_size - 1;
    if (!layout->page_size || (layout->page_size & mask))
        return FM_STILL_XP5_MAPPING;

    const bool second = frame->plane >= layout->second_buffer_start;
    const uint64_t base = second ? layout->second_buffer_start : layout->window_start;
    const uint64_t limit = second ? layout->window_end : layout->second_buffer_start;
    const uint64_t allocation = ((uint64_t)frame->bytes + mask) & ~mask;
    if ((base & mask) || allocation > limit - base)
        return FM_STILL_XP5_MAPPING;

    const uint64_t offset = frame->plane - base;
    const uint32_t x_bytes = offset % frame->stride;
    if (x_bytes > frame->stride - frame->width_bytes)
        return FM_STILL_XP5_GEOMETRY;
    const uint64_t row_start = offset - x_bytes;
    const uint64_t rows_bytes = (uint64_t)frame->height * frame->stride;
    if (row_start > layout->max_buffer_bytes || rows_bytes > layout->max_buffer_bytes - row_start)
        return FM_STILL_XP5_SIZE;
    /* The 16:9 encoder descriptor can report the cropped row span instead
     * of the allocation size. Bound those rows by the containing stock slot. */
    if (rows_bytes != frame->bytes &&
        (row_start > frame->bytes || rows_bytes > frame->bytes - row_start))
        return FM_STILL_XP5_SIZE;

    const uint64_t first_page = frame->plane & ~mask;
    const uint64_t last_byte = base + row_start + rows_bytes - frame->stride +
                               x_bytes + frame->width_bytes - 1;
    if ((last_byte & ~mask) + layout->page_size > limit)
        return FM_STILL_XP5_MAPPING;
    *mapping = (FM_StillXP5Mapping){
        .page_start = first_page, .page_bytes = (last_byte & ~mask) - first_page + layout->page_size,
        .crop_offset = offset,
    };
    return FM_STILL_XP5_QUALIFIED;
}

bool FM_StillXP5Window(const FM_StillXP5Layout *layout, const FM_StillXP5Frame *frame,
                       FM_StillRect window, FM_StillXP5Frame *out)
{
    FM_StillXP5Mapping mapping;
    if (FM_StillXP5Qualify(layout, frame, &mapping) != FM_STILL_XP5_QUALIFIED)
        return false;

    return FM_StillXP5Subview(frame, window.x, window.y, window.width, window.height, out);
}

static FM_StillShot capture(const FM_StillXP5Frame *frame, const FM_StillFilm *film)
{
    return (FM_StillShot){
        .picture_id = frame->plane, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG,
        .drive = FM_STILL_SINGLE, .film = film,
    };
}

/* Skip the remap and whole-plane cache work when all effects are off.
 * active is a pixel-free predicate. The chain checks it again before
 * prepare in case the user turns an effect off during the remap. */
bool FM_StillXP5NeedsPlane(const FM_StillChain *chain, const FM_StillXP5Frame *frame,
                           const FM_StillFilm *film)
{
    const FM_StillShot shot = capture(frame, film);
    for (size_t i = 0; i < chain->count; ++i) {
        const FM_StillEntry *entry = &chain->entries[i];
        FM_StillShot asked = shot;
        if (!FM_StillVisible(entry->feature))
            continue;
        if (entry->feature && entry->feature->latch && !(asked.settings = entry->feature->latch(&shot)))
            continue;
        if (entry->pass->active(entry->pass->self, &asked))
            return true;
    }
    return false;
}

FM_StillResult FM_StillXP5Offer(FM_StillChain *chain, FM_StillReceipt *receipt,
                                FM_StillXP5Counts *counts, const FM_StillXP5Frame *frame,
                                const FM_StillFilm *film)
{
    if (receipt->result != FM_STILL_UNOFFERED)
        return receipt->result;

    const FM_StillShot shot = capture(frame, film);
    const uint32_t width = frame->width_bytes / 2;
    const FM_StillDescription description = {
        .width = width, .height = frame->height,
        .saved = {0, 0, width, frame->height}, .saved_scale_q12 = 4096,
        .kept = {0, 0, width, frame->height},
    };
    ++counts->offered;
    FM_StillResult result = FM_StillOffer(chain, receipt, &shot, &description);
    counts->applied += result == FM_STILL_APPLIED;
    counts->withheld += result == FM_STILL_WITHHELD;
    return result;
}
