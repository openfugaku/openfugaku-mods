/* The X-Processor 4 still JPEG stages (fm_jpeg_stages.h).
 *
 * jpeg_encoder_program programs the encoder from a descriptor for each image of a shot, and again
 * when stock repeats an encode (fm_jpeg_stages.h); its entry hook runs each registered stage's
 * encode function on it. still_header_build calls
 * exif_record_fill to fill the Exif record before the serializer writes it; a call hook runs the
 * stock fill, then each stage's dimensions function on the record's PixelXDimension and
 * PixelYDimension (LONG, adjacent). Where the call sits, how many stack words it passes and where
 * the record holds the width are target fields. */
#include "fm_hook.h"
#include "../include/fm_jpeg_stages.h"
#include "encoder_xp4_target.generated.h"

enum { MAX_STAGES = 4 };

static struct { const struct FM_StillJpegStage *stage; int priority; } stages[MAX_STAGES];
static int stage_count;

int FM_StillJpeg_registerStage(const struct FM_StillJpegStage *stage, int priority)
{
    int i, at;
    if (!stage) return 0;
    for (i = 0; i < stage_count; ++i)
        if (stages[i].stage == stage) return 1;
    if (stage_count == MAX_STAGES) return 0;
    for (at = 0; at < stage_count && stages[at].priority <= priority; ++at) {}
    for (i = stage_count; i > at; --i) stages[i] = stages[i - 1];
    stages[at].stage = stage;
    stages[at].priority = priority;
    ++stage_count;
    return 1;
}

int FM_StillJpeg_encodeStages(unsigned int *args)
{
    int i;
    for (i = 0; i < stage_count; ++i)
        if (stages[i].stage->encode) stages[i].stage->encode((unsigned int *)args[0]);
    return 0;
}

FM_HOOK_ENTRY_ARGS(jpeg_encoder_program, FM_StillJpeg_encodeStages);

#if ENCODER_XP4_EXIF_FILL_STACK_WORDS == 4
#define EXIF_EXTRA , unsigned int a7
#define EXIF_PASS , a7
#elif ENCODER_XP4_EXIF_FILL_STACK_WORDS == 3
#define EXIF_EXTRA
#define EXIF_PASS
#else
#error "exif_fill_stack_words must be 3 or 4"
#endif

extern void exif_record_fill(unsigned int context, unsigned int a1, unsigned int a2, unsigned int record,
                             unsigned int a4, unsigned int a5, unsigned int a6 EXIF_EXTRA);
extern char still_header_build[];

void FM_StillJpeg_exifFillStages(unsigned int context, unsigned int a1, unsigned int a2, unsigned int record,
                                 unsigned int a4, unsigned int a5, unsigned int a6 EXIF_EXTRA)
{
    int i;
    exif_record_fill(context, a1, a2, record, a4, a5, a6 EXIF_PASS);
    if (!record) return;
    for (i = 0; i < stage_count; ++i)
        if (stages[i].stage->dimensions)
            stages[i].stage->dimensions((unsigned int *)(record + ENCODER_XP4_EXIF_PIXEL_X_OFFSET),
                                        (unsigned int *)(record + ENCODER_XP4_EXIF_PIXEL_X_OFFSET + 4u));
}

FM_HOOK_BL((unsigned int)&still_header_build + ENCODER_XP4_EXIF_FILL_CALL_OFFSET, FM_StillJpeg_exifFillStages);
