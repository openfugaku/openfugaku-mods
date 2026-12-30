#ifndef FM_FRAME_PREVIEW_XP5_STOP_WORD_H
#define FM_FRAME_PREVIEW_XP5_STOP_WORD_H

#include <stdint.h>

/* FM_FramePreview_stop_requested has two writers: the loader stores 1 from
 * outside (its stop request), and the drain and the retreat set and clear
 * their own bits. Each of their changes is one atomic read-modify-write, so a
 * store by the loader can never land between a read and a write and be lost
 * (the loader would then wait for a drain that never comes). */
static inline void FM_FramePreviewXp5_stopRaise(uint32_t *word, uint32_t bits)
{
    __atomic_fetch_or(word, bits, __ATOMIC_ACQ_REL);
}

static inline void FM_FramePreviewXp5_stopLower(uint32_t *word, uint32_t bits)
{
    __atomic_fetch_and(word, ~bits, __ATOMIC_ACQ_REL);
}

#endif
