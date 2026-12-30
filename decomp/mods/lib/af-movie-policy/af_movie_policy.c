/* Pure Movie AF-C cadence arrival-skip (Fix A) and standby smooth-glide policy. */
#include "af_movie_policy.h"

void FM_AfMoviePolicy_init(FM_AfMoviePolicyState *state, uint32_t flags)
{
    if (!state)
        return;
    state->magic = FM_AFMOVIE_POLICY_MAGIC;
    state->version = FM_AFMOVIE_POLICY_VERSION;
    state->flags = flags;
    state->reserved = 0;
    state->arrival_calls = 0;
    state->arrival_bypassed = 0;
    state->arrival_guarded_move = 0;
    state->arrival_stock = 0;
    state->speed_calls = 0;
    state->speed_glided = 0;
    state->speed_stock = 0;
    state->last_speed_index = 0;
}

int FM_AfMoviePolicy_shouldSkipArrivalInvalidation(FM_AfMoviePolicyState *state,
                                                   uint32_t recording_state, uint32_t desc_kind,
                                                   uint32_t large_move_flag)
{
    if (!state)
        return 0;
    state->arrival_calls++;
    if ((state->flags & FM_AFMOVIE_FLAG_ARRIVAL_SKIP) != 0 &&
        recording_state == FM_AFMOVIE_REC_STATE_RECORDING &&
        desc_kind == FM_AFMOVIE_DESC_KIND_RECORDING) {
        if (large_move_flag == 0u) {
            state->arrival_bypassed++;
            return 1;
        }
        state->arrival_guarded_move++;
    }
    state->arrival_stock++;
    return 0;
}

uint32_t FM_AfMoviePolicy_effectiveDriveKind(FM_AfMoviePolicyState *state, uint32_t record_mode,
                                             uint32_t drive_kind, uint32_t speed_index)
{
    if (!state)
        return drive_kind;
    state->speed_calls++;
    if ((state->flags & FM_AFMOVIE_FLAG_STANDBY_GLIDE) != 0 &&
        record_mode == FM_AFMOVIE_RECORD_MODE_MOVIE &&
        drive_kind == FM_AFMOVIE_DRIVE_KIND_STANDBY &&
        speed_index <= FM_AFMOVIE_SPEED_INDEX_MAX) {
        state->speed_glided++;
        state->last_speed_index = speed_index;
        return FM_AFMOVIE_DRIVE_KIND_RECORDING;
    }
    state->speed_stock++;
    return drive_kind;
}
