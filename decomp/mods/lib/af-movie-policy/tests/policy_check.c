/* Host C tests for the pure Movie AF-C cadence arrival-skip and standby-glide policy. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "af_movie_policy.h"

static void test_arrival_skip_guards(void)
{
    FM_AfMoviePolicyState s;

    /* Disabled: always forwards to stock. */
    FM_AfMoviePolicy_init(&s, 0u);
    assert(s.magic == FM_AFMOVIE_POLICY_MAGIC);
    assert(s.version == FM_AFMOVIE_POLICY_VERSION);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 0u) == 0);
    assert(s.arrival_calls == 1u && s.arrival_bypassed == 0u && s.arrival_stock == 1u);

    /* Enabled: only recording (state 3) + kind 3 + large_move_flag == 0 bypasses. */
    FM_AfMoviePolicy_init(&s, FM_AFMOVIE_FLAG_ARRIVAL_SKIP);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 0u) == 1);
    assert(s.arrival_bypassed == 1u && s.arrival_stock == 0u);

    /* Large-movement flag (+0x1f0 == 1) must preserve stock rejection branch. */
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 1u) == 0);
    assert(s.arrival_guarded_move == 1u && s.arrival_stock == 1u);

    /* Non-recording states (standby 0, starting 2, stopping 4) stay stock. */
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 0u, 3u, 0u) == 0);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 2u, 3u, 0u) == 0);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 4u, 3u, 0u) == 0);

    /* Non-kind-3 descriptors (kind 1 stills/standby, kind 2, kind 5) stay stock. */
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 1u, 0u) == 0);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 2u, 0u) == 0);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 5u, 0u) == 0);
    assert(s.arrival_calls == 8u && s.arrival_bypassed == 1u && s.arrival_guarded_move == 1u &&
           s.arrival_stock == 7u);
}

static void test_standby_glide_guards(void)
{
    FM_AfMoviePolicyState s;

    /* Disabled: kind 1 stays kind 1 even in Movie mode. */
    FM_AfMoviePolicy_init(&s, 0u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 5u) == 1u);
    assert(s.speed_glided == 0u && s.speed_stock == 1u);

    /* Enabled: Movie mode + kind 1 + valid AF SPEED index (0..10) -> kind 3. */
    FM_AfMoviePolicy_init(&s, FM_AFMOVIE_FLAG_STANDBY_GLIDE);
    for (uint32_t idx = 0u; idx <= 10u; ++idx) {
        assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, idx) == 3u);
        assert(s.last_speed_index == idx);
    }
    assert(s.speed_glided == 11u && s.speed_stock == 0u);

    /* Out-of-range speed index (> 10) stays stock for table bounds safety. */
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 11u) == 1u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 255u) == 1u);

    /* Stills mode (record_mode != 0x2d) stays stock even for kind 1. */
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x00u, 1u, 5u) == 1u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x02u, 1u, 5u) == 1u);

    /* Already-recording kind 3 and other kinds (0, 2, 4) stay unchanged. */
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 3u, 5u) == 3u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 0u, 5u) == 0u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 2u, 5u) == 2u);
    assert(s.speed_calls == 18u && s.speed_glided == 11u && s.speed_stock == 7u);
}

static void test_preset_and_independent_flags(void)
{
    FM_AfMoviePolicyState s;

    FM_AfMoviePolicy_init(&s, FM_AFMOVIE_PRESET_DEFAULT);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 0u) == 1);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 2u) == 0);
    assert(s.arrival_guarded_move == 1u && s.arrival_stock == 1u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 7u) == 3u);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 11u) == 1u);
    assert(s.last_speed_index == 7u);

    FM_AfMoviePolicy_init(&s, FM_AFMOVIE_FLAG_ARRIVAL_SKIP);
    assert(FM_AfMoviePolicy_effectiveDriveKind(&s, 0x2du, 1u, 7u) == 1u);
    FM_AfMoviePolicy_init(&s, FM_AFMOVIE_FLAG_STANDBY_GLIDE);
    assert(FM_AfMoviePolicy_shouldSkipArrivalInvalidation(&s, 3u, 3u, 0u) == 0);
}

int main(void)
{
    test_arrival_skip_guards();
    test_standby_glide_guards();
    test_preset_and_independent_flags();
    printf("af_movie_policy: OK\n");
    return 0;
}
