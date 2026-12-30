/* Pure Movie AF-C cadence arrival-skip (Fix A) and standby smooth-glide policy.
 *
 * No firmware addresses, no I/O, no RTOS dependencies. Shared by the X-Processor 5
 * layered provider (lib/focus/xp5/af-tune), xh2-533-af-tune, and host C tests.
 */
#ifndef FM_AF_MOVIE_POLICY_H
#define FM_AF_MOVIE_POLICY_H

#include <stddef.h>
#include <stdint.h>

#define FM_AFMOVIE_POLICY_MAGIC 0x414d3531u /* "AM51" */
#define FM_AFMOVIE_POLICY_VERSION 1u

#define FM_AFMOVIE_RECORD_MODE_MOVIE   0x2du /* eRecordMode == MOVIE */
#define FM_AFMOVIE_REC_STATE_RECORDING 3u    /* movie_recording_state == active recording */
#define FM_AFMOVIE_DESC_KIND_RECORDING 3u    /* Movie AF-C recording phase descriptor kind */
#define FM_AFMOVIE_DRIVE_KIND_STANDBY  1u    /* Stock Movie standby unthrottled drive kind */
#define FM_AFMOVIE_DRIVE_KIND_RECORDING 3u   /* Stock Movie recording eased AF SPEED drive kind */
#define FM_AFMOVIE_SPEED_INDEX_MAX     10u   /* AF SPEED -5..+5 (11-entry table 0..10) */

/* Feature flags (FM_AfMoviePolicyState.flags). */
#define FM_AFMOVIE_FLAG_ARRIVAL_SKIP  (1u << 0) /* Fix A: skip mid-frame arrival invalidation */
#define FM_AFMOVIE_FLAG_STANDBY_GLIDE (1u << 1) /* Movie standby kind 1 -> 3 at live AF SPEED */

#define FM_AFMOVIE_PRESET_DEFAULT (FM_AFMOVIE_FLAG_ARRIVAL_SKIP | FM_AFMOVIE_FLAG_STANDBY_GLIDE)

typedef struct FM_AfMoviePolicyState {
    uint32_t magic;                /* 0x00: FM_AFMOVIE_POLICY_MAGIC */
    uint32_t version;              /* 0x04: FM_AFMOVIE_POLICY_VERSION */
    uint32_t flags;                /* 0x08: active FM_AFMOVIE_FLAG_* mask (0 = stock passthrough) */
    uint32_t reserved;             /* 0x0c */
    uint32_t arrival_calls;        /* 0x10: total af_movie_lens_arrived_site calls */
    uint32_t arrival_bypassed;     /* 0x14: arrival checks forced false -> compensation path */
    uint32_t arrival_guarded_move; /* 0x18: recording kind-3 calls left stock due to +0x1f0 == 1 */
    uint32_t arrival_stock;        /* 0x1c: arrival calls forwarded to stock */
    uint32_t speed_calls;          /* 0x20: total af_drive_speed_call_site calls */
    uint32_t speed_glided;         /* 0x24: Movie standby kind 1 rewritten to kind 3 */
    uint32_t speed_stock;          /* 0x28: drive-speed calls left unchanged */
    uint32_t last_speed_index;     /* 0x2c: most recent AF SPEED index seen on a glided call */
} FM_AfMoviePolicyState;

_Static_assert(sizeof(FM_AfMoviePolicyState) == 0x30, "FM_AfMoviePolicyState size");
_Static_assert(offsetof(FM_AfMoviePolicyState, flags) == 0x08, "flags offset");

void FM_AfMoviePolicy_init(FM_AfMoviePolicyState *state, uint32_t flags);

/* Safe Fix A gate at af_movie_lens_arrived_site:
 * Returns 1 when the caller should return 0 (not arrived, taking stock's compensation path)
 * instead of calling af_movie_lens_arrival_test. Requires:
 *   - FM_AFMOVIE_FLAG_ARRIVAL_SKIP enabled
 *   - active movie recording (recording_state == 3)
 *   - Movie AF-C recording descriptor (desc_kind == 3)
 *   - no large-movement guard flag set (large_move_flag == 0, preserving stock's 0x115a4 check). */
int FM_AfMoviePolicy_shouldSkipArrivalInvalidation(FM_AfMoviePolicyState *state,
                                                   uint32_t recording_state, uint32_t desc_kind,
                                                   uint32_t large_move_flag);

/* Movie Standby Glide gate at af_drive_speed_call_site:
 * Returns FM_AFMOVIE_DRIVE_KIND_RECORDING (3) when FM_AFMOVIE_FLAG_STANDBY_GLIDE is enabled,
 * the camera is in Movie mode (record_mode == 0x2d), drive_kind == 1 (standby), and
 * speed_index <= 10; otherwise returns drive_kind unchanged. */
uint32_t FM_AfMoviePolicy_effectiveDriveKind(FM_AfMoviePolicyState *state, uint32_t record_mode,
                                             uint32_t drive_kind, uint32_t speed_index);

#endif /* FM_AF_MOVIE_POLICY_H */
