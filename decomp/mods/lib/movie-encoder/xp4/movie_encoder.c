/* X-Processor 4 movie encoder provider.
 *
 * movie_encoder_row_match runs once each time the camera sets up a recording.
 * It finds the encoder-table row of the movie mode and reads the row's rate
 * id through cfgstore_get24 (kbit/s; the BL is movie_encoder_rate_call). It
 * scales the rate by the two frame-rate factors and stores rate << 10 in the
 * recording record. The recording setup then copies that word into the
 * encoder parameter block (movie_encoder_params +0x10), which the encoder
 * driver sends as the target rate.
 *
 * The hook replaces that BL: it calls the stock getter, asks the registered
 * query for the stream the movie type selects, and changes only the value it
 * returns. The movie type is the byte at FM_MOVIE_ENCODER_XP4_TYPE_OFFSET of
 * the record settings (movie_record_settings_pointer); the target declares
 * which types record 1920x1080 and which 3840x2160. Other types (high speed)
 * keep the stock rate. The camera's config bank is never written.
 *
 * The host code passes the rate on as a full word, so the cap
 * (FM_MOVIE_ENCODER_FHD_MAX_KBPS, for 4K too) is a stand-in: the stock menu's
 * largest rate, not a measured encoder limit. The clip query is stored and not
 * applied: the clip budget is not traced on these bodies. */
#include "x70mod.h"
#include "../include/fm_movie_encoder.h"

#if !defined(FM_MOVIE_ENCODER_XP4_TYPE_OFFSET) || !defined(FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE) || \
    !defined(FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE) || !defined(FM_MOVIE_ENCODER_XP4_UHD_LAST_TYPE)
#error "lib/movie-encoder/xp4 needs the target's FM_MOVIE_ENCODER_XP4_* defines"
#endif

extern char movie_encoder_rate_call[];
extern unsigned char *volatile movie_record_settings_pointer;
unsigned int cfgstore_get24(unsigned int id);

enum { MAX_RATE_KBPS = FM_MOVIE_ENCODER_FHD_MAX_KBPS };

static FM_MovieEncoder_RateQuery rate_query;
static FM_MovieEncoder_ClipQuery clip_query;
/* Walkthrough evidence: the last rate id the hook saw, the stock rate, the
 * rate returned (kbit/s), the movie type and the stream it selected
 * (FM_MovieEncoder_STREAMS for none). */
X70_SHARED uint32_t FM_MovieEncoder_rateEvidence[5];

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

bool FM_MovieEncoder_limitsClips(void) { return false; }

static unsigned int stream_of(unsigned int type)
{
    if (type == FM_MOVIE_ENCODER_XP4_FULL_HD_TYPE) return FM_MovieEncoder_FULL_HD;
    if (type >= FM_MOVIE_ENCODER_XP4_UHD_FIRST_TYPE && type <= FM_MOVIE_ENCODER_XP4_UHD_LAST_TYPE)
        return FM_MovieEncoder_UHD;
    return FM_MovieEncoder_STREAMS;
}

unsigned int FM_MovieEncoder_rate(unsigned int id)
{
    unsigned int rate = cfgstore_get24(id);
    const unsigned char *settings = movie_record_settings_pointer;
    /* The word holds all ones once a recording has ended; then no type is known. */
    bool known = settings && settings != (const unsigned char *)~0u;
    unsigned int type = known ? settings[FM_MOVIE_ENCODER_XP4_TYPE_OFFSET] : 0;
    unsigned int stream = known ? stream_of(type) : FM_MovieEncoder_STREAMS;
    FM_MovieEncoder_rateEvidence[0] = id;
    FM_MovieEncoder_rateEvidence[1] = rate;
    FM_MovieEncoder_rateEvidence[3] = type;
    FM_MovieEncoder_rateEvidence[4] = stream;
    if (stream < FM_MovieEncoder_STREAMS && rate_query) {
        uint32_t wanted = rate_query((enum FM_MovieEncoder_Stream)stream);
        if (wanted) rate = wanted < MAX_RATE_KBPS ? wanted : MAX_RATE_KBPS;
    }
    FM_MovieEncoder_rateEvidence[2] = rate;
    return rate;
}
FM_HOOK_BL(movie_encoder_rate_call, FM_MovieEncoder_rate);
