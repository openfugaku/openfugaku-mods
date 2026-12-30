/* Host checks for the PLAY entry cover's transitions (xpp-gl/playback_cover.h).
 *
 * Stock's playback entry must not be visible from PLAY entry until the
 * page provider has its first frame up: the cover is armed only in PLAY, the
 * commit that programs the page's frame or the provider ends it, and every
 * close, mode change and pool reset drops it again. */
#include "../playback_cover.h"

#include <stdio.h>

#define CHECK(condition)                                                 \
    do {                                                                 \
        if (!(condition)) {                                              \
            printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                    \
        }                                                                \
    } while (0)

static int checks_armed_only_in_play(void)
{
    struct FM_XppPlaybackCover cover = {0};
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    /* REC, SET-UP and SETUP_PLAY never arm it. */
    FM_xpp_playback_cover_set(&cover, 0, 1);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    /* PLAY entry arms it. */
    FM_xpp_playback_cover_set(&cover, 1, 1);
    CHECK(FM_xpp_playback_cover_armed(&cover));
    return 0;
}

static int checks_ended_by_page_frame(void)
{
    struct FM_XppPlaybackCover cover = {0};
    FM_xpp_playback_cover_set(&cover, 1, 1);
    /* The commit that programs the page's own frame ends the entry. */
    FM_xpp_playback_cover_framed(&cover);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    /* And a later release stays released. */
    FM_xpp_playback_cover_set(&cover, 1, 0);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    return 0;
}

static int checks_held_past_page_frame(void)
{
    struct FM_XppPlaybackCover cover = {0};
    FM_xpp_playback_cover_set(&cover, 0, FM_XPP_PLAYBACK_COVER_HELD);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    FM_xpp_playback_cover_set(&cover, 1, FM_XPP_PLAYBACK_COVER_HELD);
    FM_xpp_playback_cover_framed(&cover);
    CHECK(FM_xpp_playback_cover_armed(&cover));
    /* A stock screen taking the panel ends it, as does the provider. */
    FM_xpp_playback_cover_taken(&cover);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    FM_xpp_playback_cover_set(&cover, 1, FM_XPP_PLAYBACK_COVER_HELD);
    FM_xpp_playback_cover_set(&cover, 1, 0);
    CHECK(!FM_xpp_playback_cover_armed(&cover));
    return 0;
}

static int checks_dropped_on_leave_and_rearmed(void)
{
    struct FM_XppPlaybackCover cover = {0};
    for (unsigned int entry = 0; entry < 3; ++entry) {
        FM_xpp_playback_cover_set(&cover, 1, 1);
        CHECK(FM_xpp_playback_cover_armed(&cover));
        /* Leaving PLAY, a close or a pool reset drops it. */
        FM_xpp_playback_cover_set(&cover, 1, 0);
        CHECK(!FM_xpp_playback_cover_armed(&cover));
        /* A mode change out of PLAY also has to end it. */
        FM_xpp_playback_cover_set(&cover, 1, 1);
        FM_xpp_playback_cover_set(&cover, 0, 0);
        CHECK(!FM_xpp_playback_cover_armed(&cover));
    }
    return 0;
}

int main(void)
{
    int failed = 0;
    struct { const char *name; int (*run)(void); } checks[] = {
        {"armed-only-in-play", checks_armed_only_in_play},
        {"ended-by-page-frame", checks_ended_by_page_frame},
        {"held-past-page-frame", checks_held_past_page_frame},
        {"dropped-on-leave-and-rearmed", checks_dropped_on_leave_and_rearmed},
    };
    for (unsigned i = 0; i < sizeof checks / sizeof *checks; ++i) {
        const int result = checks[i].run();
        printf("%s: %s\n", checks[i].name, result ? "FAIL" : "ok");
        failed |= result;
    }
    return failed;
}
