#include "../include/fm_playback_cursor.h"
#include "playback_cursor_xp5_target.generated.h"

_Static_assert((PLAYBACK_CURSOR_XP5_PLAYBACK_CURSOR_ADDRESS % 4u) == 0,
               "playback_cursor_address must be word aligned");

/* The stock cursor is written by the playback task without a lock, so the fields
 * are read twice and used only when both reads agree. */
int FM_PlaybackCursor_read(struct FM_PlaybackCursor *out)
{
    const volatile uint8_t *base =
        (const volatile uint8_t *)(uintptr_t)PLAYBACK_CURSOR_XP5_PLAYBACK_CURSOR_ADDRESS;
    for (int attempt = 0; attempt < 4; ++attempt) {
        struct FM_PlaybackCursor first, second;
        first.count = *(const volatile uint32_t *)(base + 0);
        first.index = *(const volatile uint32_t *)(base + 4);
        first.folder = *(const volatile uint16_t *)(base + 8);
        first.file = *(const volatile uint16_t *)(base + 10);
        second.count = *(const volatile uint32_t *)(base + 0);
        second.index = *(const volatile uint32_t *)(base + 4);
        second.folder = *(const volatile uint16_t *)(base + 8);
        second.file = *(const volatile uint16_t *)(base + 10);
        if (first.count != second.count || first.index != second.index ||
            first.folder != second.folder || first.file != second.file)
            continue;
        if (first.count == 0u || first.index >= first.count || first.folder < 100u ||
            first.folder > 999u || first.file < 1u || first.file > 9999u)
            return 0;
        *out = first;
        return 1;
    }
    return 0;
}
