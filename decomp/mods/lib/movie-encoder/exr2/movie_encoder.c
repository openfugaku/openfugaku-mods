/* EXR II movie encoder provider.
 *
 * capture_pipeline_start programs the codec block at 0xFFF60000 from a setup
 * struct the movie task fills: +0x00 must be 0 (encode), +0x28 is the width,
 * +0x40 the target rate in 1024 bit/s units (stock 1080p: 35758). Its first
 * call, to hw_fff480_register_service_task, runs before any register is
 * written, with the struct still in r0. Replacing the rate there keeps the
 * stock E08 write and both registers stock derives from it (E20, E24)
 * consistent. encoder_setup.py byte-checks this per body.
 *
 * Requests only lower the stock rate: rate = min(stock, requested). The clip
 * query is stored and not applied; EXR II has no clip hook. The config bank
 * and calibration area are never written. */
#include "x70mod.h"
#include "../include/fm_movie_encoder.h"
#include "encoder_setup_target.h"

void capture_pipeline_start(void);
int hw_fff480_register_service_task(void);

enum { FULL_HD_WIDTH = 1920 };

static FM_MovieEncoder_RateQuery rate_query;
static FM_MovieEncoder_ClipQuery clip_query;
/* Walkthrough evidence: setup calls seen, and the last 1080p stock and
 * written rate in the setup record's 1024 bit/s units. */
X70_SHARED unsigned int FM_MovieEncoderExr2_hookCalls;
X70_SHARED unsigned int FM_MovieEncoderExr2_stockRate;
X70_SHARED unsigned int FM_MovieEncoderExr2_writtenRate;

bool FM_MovieEncoder_hasStream(enum FM_MovieEncoder_Stream stream)
{
    return stream == FM_MovieEncoder_FULL_HD;
}

uint32_t FM_MovieEncoder_maxRateKbps(enum FM_MovieEncoder_Stream stream)
{
    return stream == FM_MovieEncoder_FULL_HD ? FM_MOVIE_ENCODER_FHD_MAX_KBPS : 0;
}

void FM_MovieEncoder_setRateQuery(FM_MovieEncoder_RateQuery query) { rate_query = query; }

void FM_MovieEncoder_setClipQuery(FM_MovieEncoder_ClipQuery query) { clip_query = query; }

bool FM_MovieEncoder_limitsClips(void) { return false; }

static int setup(unsigned char *record)
{
    unsigned short *rate = (unsigned short *)(record + FM_MOVIE_ENCODER_EXR2_STRUCT_RATE);
    uint32_t wanted = 0;
    ++FM_MovieEncoderExr2_hookCalls;
    if (!*(unsigned int *)record &&
        *(unsigned short *)(record + FM_MOVIE_ENCODER_EXR2_STRUCT_WIDTH) == FULL_HD_WIDTH) {
        FM_MovieEncoderExr2_stockRate = *rate;
        if (rate_query) wanted = rate_query(FM_MovieEncoder_FULL_HD);
        if (wanted) {
            uint32_t converted = (wanted * 1000u + 512u) / 1024u;
            if (converted && converted < *rate) *rate = (unsigned short)converted;
        }
        FM_MovieEncoderExr2_writtenRate = *rate;
    }
    return hw_fff480_register_service_task();
}
FM_HOOK_CALL(capture_pipeline_start, hw_fff480_register_service_task,
              FM_MOVIE_ENCODER_EXR2_SERVICE_CALL, setup);
