/* Movie encoder requests: what the next recording's stream should use.
 *
 * A feature registers a query once (at boot); the provider asks it each time
 * the camera sets up a recording, so a menu change takes effect at the next
 * recording. Requests are RAM-only: the provider never writes the camera's
 * own settings or configuration. */
#ifndef FM_MOVIE_ENCODER_H
#define FM_MOVIE_ENCODER_H

#include <stdbool.h>
#include <stdint.h>

/* FM_MOVIE_ENCODER_4K: 1 where the provider records 4K. A feature leaves its 4K
 * controls out of the build where it is 0. A body with no provider has no
 * streams header: its features still compile, and the build leaves them out
 * because the functions below are undefined there. */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include(<target/fm_movie_encoder_streams.h>)
#include <target/fm_movie_encoder_streams.h>
#else
#define FM_MOVIE_ENCODER_4K 0
#define FM_MOVIE_ENCODER_FHD_MAX_KBPS 0
#endif

enum FM_MovieEncoder_Stream {
    FM_MovieEncoder_FULL_HD = 0, /* 1920x1080, every frame rate */
    FM_MovieEncoder_UHD = 1,     /* 3840x2160, every frame rate */
    FM_MovieEncoder_STREAMS = 2,
};

/* Whether this camera records the stream and the provider can set its rate. */
bool FM_MovieEncoder_hasStream(enum FM_MovieEncoder_Stream stream);
/* Largest rate the provider passes on for the stream, in kbit/s. On X-Processor 4 it is the largest rate the stock
 * menu offers, not a measured limit of the encoder. */
uint32_t FM_MovieEncoder_maxRateKbps(enum FM_MovieEncoder_Stream stream);

/* Target rate in kbit/s for the stream; 0 keeps the camera's own rate. A rate
 * above FM_MovieEncoder_maxRateKbps(stream) is clamped to it. */
typedef uint32_t (*FM_MovieEncoder_RateQuery)(enum FM_MovieEncoder_Stream stream);
void FM_MovieEncoder_setRateQuery(FM_MovieEncoder_RateQuery query);

/* Longest clip in seconds for every stream; 0 keeps the camera's own limit.
 * The provider never shortens a clip: an answer below the camera's limit
 * keeps the camera's. Card space, file splitting and the camera's
 * temperature stop still end a recording. */
typedef uint32_t (*FM_MovieEncoder_ClipQuery)(void);
void FM_MovieEncoder_setClipQuery(FM_MovieEncoder_ClipQuery query);
/* Whether this provider applies the clip query; a body without a clip hook
 * stores the query and keeps the camera's own limit. */
bool FM_MovieEncoder_limitsClips(void);

/* On bodies with HEVC choices, enroll them once before the stock lists are
 * built. Visibility is independent of frame size; some sizes require the
 * 10-bit stream and the log curve together. Playback follows the file. */
void FM_MovieEncoder_enrollHevc(void);
void FM_MovieEncoder_offerHevc(bool offered);
bool FM_MovieEncoder_hevcOffered(void);
bool FM_MovieEncoder_hevcLogActive(void);

#endif
