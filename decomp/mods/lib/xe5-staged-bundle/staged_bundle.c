#include "fm_xe5_staged_bundle.h"
#include "fm_xe5_card_bundle.h"
#include "fm_xp5_staged_file.h"

static bool pages(FM_Xe5StagedPage page, void *context, uintptr_t first, uintptr_t end)
{
    for (uintptr_t at = first & ~(uintptr_t)(FM_XE5_PAGE_SIZE - 1); at < end; at += FM_XE5_PAGE_SIZE)
        if (!page(context, at))
            return false;
    return true;
}

static FM_Xe5StagedReason look(FM_Xe5StagedState *state, FM_Xe5StagedBundle *bundle, void *memory,
                               uint32_t capacity, FM_Xe5StagedPage page, void *context)
{
    const uintptr_t base = (uintptr_t)memory;
    volatile struct FM_Xp5StagedFile *file = memory;
    if ((base & 3) || capacity < sizeof *file || !pages(page, context, base, base + sizeof *file))
        return FM_XE5_STAGED_UNMAPPED;
    if (file->magic != FM_XP5_STAGED_FILE_MAGIC)
        return FM_XE5_STAGED_ABSENT;
    /* The length decides which pages are read: believe it only below the capacity. */
    const uint32_t length = file->length;
    if (length > capacity - sizeof *file)
        return FM_XE5_STAGED_DESCRIPTOR;
    state->length = length;
    if (!pages(page, context, base, base + sizeof *file + ((length + 3) & ~3u)))
        return FM_XE5_STAGED_UNMAPPED;
    const uint8_t *bytes;
    uint32_t checked;
    switch (FM_Xp5StagedFile_check(memory, capacity, &bytes, &checked)) {
    case FM_XP5_STAGED_FILE_OK: break;
    case FM_XP5_STAGED_FILE_ABSENT: return FM_XE5_STAGED_ABSENT;
    case FM_XP5_STAGED_FILE_SUM: return FM_XE5_STAGED_SUM;
    default: return FM_XE5_STAGED_DESCRIPTOR;
    }
    switch (FM_Xe5Bundle_fileCheck(bytes, checked)) {
    case FM_XE5_FILE_OK: break;
    case FM_XE5_FILE_HEADER: return FM_XE5_STAGED_HEADER;
    case FM_XE5_FILE_LENGTH: return FM_XE5_STAGED_LENGTH;
    case FM_XE5_FILE_IMAGE_CRC: return FM_XE5_STAGED_IMAGE_CRC;
    default: return FM_XE5_STAGED_WORDS_CRC;
    }
    file->magic = 0;
    *bundle = (FM_Xe5StagedBundle){.bytes = bytes, .length = checked};
    return FM_XE5_STAGED_TAKEN;
}

void FM_Xe5StagedBundle_lookAt(FM_Xe5StagedState *state, FM_Xe5StagedBundle *bundle,
                               void *memory, uint32_t capacity, FM_Xe5StagedPage page,
                               void *context, uint32_t now)
{
    if (state->path != FM_XE5_PATH_NONE)
        return;
    state->tick = now;
    state->reason = look(state, bundle, memory, capacity, page, context);
    state->path = state->reason == FM_XE5_STAGED_TAKEN ? FM_XE5_PATH_STAGED : FM_XE5_PATH_CARD;
}

bool FM_Xe5StagedBundle_settle(FM_Xe5StagedState *state, FM_Xe5Status *status)
{
    if (state->path != FM_XE5_PATH_STAGED || !status->attempted || status->step == FM_XE5_INSTALLED)
        return false;
    /* The image is written between the destination check and the CRC-32. */
    const bool written = status->step > FM_XE5_DESTINATION && status->step != FM_XE5_PAGES;
    state->path = FM_XE5_PATH_CARD;
    state->reason = FM_XE5_STAGED_ATTEMPT;
    state->step = status->step;
    state->detail = status->detail;
    *status = (FM_Xe5Status){0};
    return written;
}

unsigned FM_Xe5StagedBundle_read(FM_Xe5StagedBundle *bundle, void *buffer, unsigned size)
{
    const unsigned left = bundle->length - bundle->cursor;
    const unsigned count = size < left ? size : left;
    /* Volatile: the copy stays a loop of loads and stores in a build without a C library. */
    const volatile uint8_t *from = bundle->bytes + bundle->cursor;
    volatile uint8_t *to = buffer;
    unsigned done = 0;
    if (!(((uintptr_t)from | (uintptr_t)to) & 7))
        for (; done + 8 <= count; done += 8)
            *(volatile uint64_t *)(to + done) = *(const volatile uint64_t *)(from + done);
    for (; done < count; ++done)
        to[done] = from[done];
    bundle->cursor += count;
    return count;
}
