/* X-Processor Pro movie encoder provider.
 *
 * movie_encoder_row_match runs when the camera sets up a recording. It finds
 * the encoder-table row of the movie mode and copies it into the recording
 * source, resolving two config-store ids on the way:
 *   - the row's rate id through cfgstore_get24 (kbit/s), kept by the source
 *     and written by the encoder setup to the codec's rate registers and, as
 *     min(rate / 8 + 1, 0x7fff) kByte/s, to its 15-bit buffer-rate field;
 *   - one of the row's two clip-limit ids through cfgstore_get16 (seconds),
 *     stored as a halfword; the record init budgets
 *     min(limit, the record arguments' remaining-time cap) x fps frames.
 * That cap is not the card's remaining time alone: the UI's remaining-time
 * calculation (movie_remain_clip_limit_call) reads the same clip-limit id
 * from a second mode table and caps the remaining seconds with it, and the
 * record start passes that capped value on. Raising only the matcher's read
 * leaves min(raised limit, stock-capped remaining) = the stock limit, so the
 * clip limit hook replaces both BLs.
 * The hooks replace those BLs (movie_encoder_rate_call,
 * movie_encoder_clip_limit_call and movie_remain_clip_limit_call); each calls
 * the stock getter, asks the registered query and changes only the value it
 * returns. The config bank, which stock writes back to flash, is never
 * written. */
#include "x70mod.h"
#include "../include/fm_movie_encoder.h"
#include "target/fm_movie_encoder_ids.h"

extern char movie_encoder_rate_call[], movie_encoder_clip_limit_call[], movie_remain_clip_limit_call[];
unsigned int cfgstore_get16(unsigned int id);
unsigned int cfgstore_get24(unsigned int id);

/* 4K has the same 15-bit field. */
enum { MAX_RATE_KBPS = FM_MOVIE_ENCODER_FHD_MAX_KBPS, LONGEST_CLIP = 0xffff };

static FM_MovieEncoder_RateQuery rate_query;
static FM_MovieEncoder_ClipQuery clip_query;
/* Walkthrough evidence: the last id each hook saw, the stock value and the
 * value returned. */
X70_SHARED uint32_t FM_MovieEncoder_rateEvidence[3], FM_MovieEncoder_clipEvidence[3];

bool FM_MovieEncoder_hasStream(enum FM_MovieEncoder_Stream stream)
{
    return (unsigned int)stream < FM_MovieEncoder_STREAMS;
}

uint32_t FM_MovieEncoder_maxRateKbps(enum FM_MovieEncoder_Stream stream)
{
    (void)stream;
    return MAX_RATE_KBPS;
}

void FM_MovieEncoder_setRateQuery(FM_MovieEncoder_RateQuery query) { rate_query = query; }

void FM_MovieEncoder_setClipQuery(FM_MovieEncoder_ClipQuery query) { clip_query = query; }

bool FM_MovieEncoder_limitsClips(void) { return true; }

static int stream_of(unsigned int id)
{
    unsigned int stream;
    for (stream = 0; stream < FM_MovieEncoder_STREAMS; ++stream) {
        unsigned int first = FM_MovieEncoder_rateIds[stream][0], last = FM_MovieEncoder_rateIds[stream][1];
        if (id >= first && id <= last && (id - first) % FM_MOVIE_ENCODER_RATE_ID_STEP == 0) return (int)stream;
    }
    return -1;
}

unsigned int FM_MovieEncoder_rate(unsigned int id)
{
    unsigned int rate = cfgstore_get24(id);
    int stream = stream_of(id);
    FM_MovieEncoder_rateEvidence[0] = id;
    FM_MovieEncoder_rateEvidence[1] = rate;
    if (stream >= 0 && rate_query) {
        uint32_t wanted = rate_query((enum FM_MovieEncoder_Stream)stream);
        if (wanted) rate = wanted < MAX_RATE_KBPS ? wanted : MAX_RATE_KBPS;
    }
    FM_MovieEncoder_rateEvidence[2] = rate;
    return rate;
}
FM_HOOK_BL(movie_encoder_rate_call, FM_MovieEncoder_rate);

unsigned int FM_MovieEncoder_clipLimit(unsigned int id)
{
    unsigned int limit = cfgstore_get16(id), wanted = clip_query ? clip_query() : 0;
    FM_MovieEncoder_clipEvidence[0] = id;
    FM_MovieEncoder_clipEvidence[1] = limit;
    if (wanted > LONGEST_CLIP) wanted = LONGEST_CLIP;
    if (wanted > limit) limit = wanted;
    FM_MovieEncoder_clipEvidence[2] = limit;
    return limit;
}
FM_HOOK_BL(movie_encoder_clip_limit_call, FM_MovieEncoder_clipLimit);
FM_HOOK_BL(movie_remain_clip_limit_call, FM_MovieEncoder_clipLimit);
