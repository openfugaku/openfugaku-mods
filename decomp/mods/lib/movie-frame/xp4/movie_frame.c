/* Movie frame provider, X-Processor 4.
 *
 * The hooks run on the recorder's tasks; the size accessors also answer the
 * display and the player. */
#include <stdint.h>
#include <string.h>

#include "x70mod.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "../include/fm_movie_frame.h"

FM_EVENT_DEFINE(FM_MovieFrameSizeAsked);
FM_EVENT_DEFINE(FM_MovieFrameClipAsked);
FM_EVENT_DEFINE(FM_MovieFramePlanning);
FM_NOTICE_EVENT_DEFINE(FM_MovieFramePlanned);
FM_EVENT_DEFINE(FM_MovieFrameOpening);
FM_NOTICE_EVENT_DEFINE(FM_MovieFrameOpened);

enum {
    /* Movie job. */
    JOB_OUTPUT_SIZE = FM_MOVIE_FRAME_JOB_OUTPUT_SIZE, /* byte: the size the scaler makes */
    JOB_SESSION = FM_MOVIE_FRAME_JOB_SESSION, /* word: the encoder session */
    JOB_FILE = FM_MOVIE_FRAME_JOB_FILE,       /* word: the movie file */
    FILE_INDEX = 0x12294,    /* word in the file: 0 for the main stream */
    SESSION_ROW_BYTES = 0x154,
    /* Frame descriptor words. */
    FRAME_ROW_BYTES = 3,
    /* MakerNote block. */
    NOTE_WIDTH = 0x226, NOTE_HEIGHT = 0x228, NOTE_RESOLUTION = 0x230,
    RESOLUTION_4K = 1, RESOLUTION_FULL_HD = 2,
    WIDTH_4K = 3840,
};

static uint32_t load(const uint8_t *base, uint32_t offset)
{
    uint32_t value;
    memcpy(&value, base + offset, sizeof value);
    return value;
}

static void store(uint8_t *base, uint32_t offset, uint32_t value) { memcpy(base + offset, &value, sizeof value); }

static void storeHalf(uint8_t *base, uint32_t offset, uint32_t value)
{
    uint16_t half = (uint16_t)value;
    memcpy(base + offset, &half, sizeof half);
}

static enum FM_MovieFrameCaller sizeCaller(uint32_t caller, int height)
{
    static const uint32_t widths[] = { FM_MOVIE_FRAME_WIDTH_FRAME_CALLERS };
    static const uint32_t heights[] = { FM_MOVIE_FRAME_HEIGHT_FRAME_CALLERS };
    const uint32_t *frames = height ? heights : widths;
    unsigned int count = height ? sizeof heights / sizeof *heights : sizeof widths / sizeof *widths;

    if (caller == (height ? FM_MOVIE_FRAME_HEIGHT_PROFILE_CALLER : FM_MOVIE_FRAME_WIDTH_PROFILE_CALLER))
        return FM_MovieFrame_ENCODER_PROFILE;
    for (unsigned int i = 0; i < count; ++i)
        if (caller == frames[i]) return FM_MovieFrame_ENCODER_FRAME;
    return FM_MovieFrame_OTHER;
}

static struct FM_MovieFrameSize askSize(const unsigned int *args, int height)
{
    struct FM_MovieFrameSize answer = {0, 0};
    FM_MovieFrameSizeAsked_emit(&(struct FM_MovieFrameSizeAsked){
        args[0], args[1], &answer, sizeCaller(args[-1], height)});
    return answer;
}

static struct FM_MovieFrameClip askClip(const uint8_t *job, int header)
{
    struct FM_MovieFrameClip answer = {0, 0, 0};
    FM_MovieFrameClipAsked_emit(&(struct FM_MovieFrameClipAsked){job, header, &answer});
    return answer;
}

__attribute__((used)) int FM_MovieFrameXp4_width(unsigned int *args)
{
    struct FM_MovieFrameSize answer = askSize(args, 0);
    if (!answer.width) return 0;
    args[0] = answer.width;
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_width, FM_MovieFrameXp4_width);

__attribute__((used)) int FM_MovieFrameXp4_height(unsigned int *args)
{
    struct FM_MovieFrameSize answer = askSize(args, 1);
    if (!answer.width) return 0;
    args[0] = answer.height;
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_height, FM_MovieFrameXp4_height);

/* movie_rsz_param_setup(job, source, destination, r3, pass, two more words) */
void FM_MovieFrameXp4_plan_stock(void);
__attribute__((used)) int FM_MovieFrameXp4_plan(unsigned int *args)
{
    uint8_t *job = (uint8_t *)(uintptr_t)args[0];
    uint32_t *destination = (uint32_t *)(uintptr_t)args[2];
    struct FM_MovieFramePlan answer = {0, 0};
    uint8_t output = 0;

    if (!job) return 0;
    FM_MovieFramePlanning_emit(&(struct FM_MovieFramePlanning){
        job, (const uint32_t *)(uintptr_t)args[1], destination, args[4] & 0xffu, &answer});
    if (answer.rowBytes && destination) destination[FRAME_ROW_BYTES] = answer.rowBytes;
    if (answer.outputSize) {
        output = job[JOB_OUTPUT_SIZE];
        job[JOB_OUTPUT_SIZE] = (uint8_t)answer.outputSize;
    }
    args[0] = FM_ENTRY_ARGS_STOCK(FM_MovieFrameXp4_plan,
                        uint32_t (uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t))(
        args[0], args[1], args[2], args[3], args[4], args[5], args[6]);
    if (answer.outputSize) job[JOB_OUTPUT_SIZE] = output;
    FM_MovieFramePlanned_emit();
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_rsz_param_setup, FM_MovieFrameXp4_plan);

/* movie_enc_open(job). The session's row length is changed for the main stream
 * alone, and never made longer than its slots. */
void FM_MovieFrameXp4_open_stock(void);
__attribute__((used)) int FM_MovieFrameXp4_open(unsigned int *args)
{
    uint8_t *job = (uint8_t *)(uintptr_t)args[0], *session, *file;
    uint32_t rowBytes, stock;
    struct FM_MovieFrameClip clip;

    if (!job) return 0;
    clip = askClip(job, 0);
    rowBytes = clip.rowBytes;
    session = (uint8_t *)(uintptr_t)load(job, JOB_SESSION);
    file = (uint8_t *)(uintptr_t)load(job, JOB_FILE);
    if (!rowBytes || !session || !file || load(file, FILE_INDEX)) return 0;
    stock = load(session, SESSION_ROW_BYTES);
    if (stock < rowBytes) return 0;
    store(session, SESSION_ROW_BYTES, rowBytes);
    FM_MovieFrameOpening_emit(&(struct FM_MovieFrameOpening){job, &clip});
    args[0] = FM_ENTRY_ARGS_STOCK(FM_MovieFrameXp4_open, uint32_t (void *))(job);
    store(session, SESSION_ROW_BYTES, stock);
    FM_MovieFrameOpened_emit();
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_enc_open, FM_MovieFrameXp4_open);

/* movie_mvtg_exif_build(job, r1, r2, MakerNote block, one more word) */
void FM_MovieFrameXp4_header_stock(void);
__attribute__((used)) int FM_MovieFrameXp4_header(unsigned int *args)
{
    uint8_t *job = (uint8_t *)(uintptr_t)args[0], *note = (uint8_t *)(uintptr_t)args[3];
    struct FM_MovieFrameClip clip;

    if (!job || !note) return 0;
    clip = askClip(job, 1);
    if (!clip.width) return 0;
    FM_ENTRY_ARGS_STOCK(FM_MovieFrameXp4_header, void (uint32_t, uint32_t, uint32_t, uint32_t, uint32_t))(
        args[0], args[1], args[2], args[3], args[4]);
    storeHalf(note, NOTE_WIDTH, clip.width);
    storeHalf(note, NOTE_HEIGHT, clip.height);
    note[NOTE_RESOLUTION] = (uint8_t)((note[NOTE_RESOLUTION] & 0xf0u) |
                                      (clip.width >= WIDTH_4K ? RESOLUTION_4K : RESOLUTION_FULL_HD));
    return 1;
}
FM_HOOK_ENTRY_ARGS(movie_mvtg_exif_build, FM_MovieFrameXp4_header);
