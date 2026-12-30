#ifndef FM_XPP_GL_PLAYBACK_COVER_H
#define FM_XPP_GL_PLAYBACK_COVER_H

/* Stock's PLAY entry draws its own playback screen on the OSD layer (spinner
 * and text, the preview, then the complete single-frame page) before a
 * playback page has a frame of its own. A page provider covers that entry by
 * keeping the shared OSD window on the module's one-pixel window
 * (window.c FM_setup_blank): stock's OSD pass is still staged, but the window
 * shows one transparent pixel instead, so nothing of it is visible. No clear
 * runs per pass.
 *
 * The cover is armed at PLAY entry, ends in the commit that programs the
 * page's own requested frame (or when the provider drops it after its first
 * frame was shown), and is dropped on every close, mode change and pool
 * reset. A provider can hold it instead: stock switches its window off and on
 * once more after the page's first frame, so a held cover stays until the
 * provider drops it, and shows the page's frame whenever there is one. It is
 * never armed outside PLAY. The state is plain data so the host
 * checks in tests/playback_cover_check.c can follow the transitions. */
enum { FM_XPP_PLAYBACK_COVER_ENTRY = 1, FM_XPP_PLAYBACK_COVER_HELD = 2 };
/* The page's exit: armed at the exit key in PLAY, it outlives the mode change
 * (stock's playback screen, then that screen over black until stock redraws
 * for REC) and ends with stock's first REC redraw or the provider. */
enum { FM_XPP_PLAYBACK_COVER_EXIT = 3 };
struct FM_XppPlaybackCover {
    unsigned int armed;   /* 0, or one of the above */
};

/* Arm (`enabled`: entry or held) or drop the cover. A call outside PLAY never arms it. */
static inline void FM_xpp_playback_cover_set(struct FM_XppPlaybackCover *cover,
                                             int play, int enabled)
{
    if (!cover) return;
    __atomic_store_n(&cover->armed, !play || !enabled ? 0u :
                     enabled >= FM_XPP_PLAYBACK_COVER_HELD ? (unsigned int)enabled : 1u,
                     __ATOMIC_RELEASE);
}

/* The commit programmed the page's own frame: the entry is over, unless the
 * provider holds the cover. */
static inline void FM_xpp_playback_cover_framed(struct FM_XppPlaybackCover *cover)
{
    unsigned int entry = FM_XPP_PLAYBACK_COVER_ENTRY;
    if (!cover) return;
    (void)__atomic_compare_exchange_n(&cover->armed, &entry, 0u, 0, __ATOMIC_ACQ_REL,
                                      __ATOMIC_RELAXED);
}

/* Something else owns the panel: the cover ends, held or not. */
static inline void FM_xpp_playback_cover_taken(struct FM_XppPlaybackCover *cover)
{
    if (!cover) return;
    __atomic_store_n(&cover->armed, 0u, __ATOMIC_RELEASE);
}

/* Read from the commit interrupt and the task that exports frames. */
static inline int FM_xpp_playback_cover_armed(const struct FM_XppPlaybackCover *cover)
{
    return cover && __atomic_load_n(&cover->armed, __ATOMIC_ACQUIRE) != 0u;
}

#endif
