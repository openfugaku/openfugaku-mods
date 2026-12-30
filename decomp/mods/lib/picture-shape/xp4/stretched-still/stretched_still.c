/* A still saved at the selected stretch on the X-Processor 4: a stage of lib/encoder/xp4 after the
 * still crop's (../still-crop), so the picture is the ratio's crop with its height reduced.
 *
 * Encoder: jpeg_encoder_program programs the encoder at 0xfffa0000 from a descriptor: pitch in
 * pixels, x, y, width, height, the source (a plane of 2-byte pixels) and its memory type (0 flat),
 * the last two at the target header's XPP_STILL_SOURCE_INDEX and XPP_STILL_MEM_TYPE_INDEX. It runs
 * for each image of a shot: the 160x120 thumbnail, the preview (320x240, the X-S10's 640x480) and
 * the main picture. The rows are rewritten only when the CPU reaches the whole window as the same
 * physical bytes in Normal read/write memory (lib/memory-map). For the main picture the window's rows are averaged down by the factor into its own first rows, in
 * place, so no frame-sized buffer or allocation is needed: output row n only overwrites rows it has
 * consumed. The window's height is then the reduced height, which the encoder writes into the SOF.
 * The cache is cleaned and invalidated before the rows are read (a still pass may have left dirty
 * lines) and cleaned afterwards, for the encoder reads memory.
 *
 * Stock encodes a picture again, with coarser tables, when its JPEG came out too large. The window
 * and the rows are then as the first encode left them, already reduced, so only the first attempt
 * reduces.
 *
 * Exif: the record's PixelYDimension takes the same height, from the picture's height alone, so it
 * does not depend on whether the header or the encode comes first.
 *
 * Preview: for a 3:2 native aspect the stock frame letterboxes the picture (preview.h). Its rows
 * are averaged, centered in the frame and the bars blanked, and the window stays the
 * whole frame; a preview the still crop has already narrowed (a wider ratio: the picture's rows
 * only) is averaged in place with its height rounded to the encoder's steps of 8. The thumbnail
 * stays stock. */
#include "fm_event.h"
#include "../../include/fm_capture_geometry.h"
#include "fm_caches.h"
#include "fm_jpeg_stages.h"
#include "fm_memory_map.h"
#include "preview.h"

enum {
    REC_MODE = 3,
    MODE_ASPECT_3_2 = 1,            /* INPUT eAspect */
    MAIN_MIN_SIZE = 1000,
    STRETCH_PRIORITY = 300,         /* after the still crop's 100 */
    /* Y0 Y1 Cb Cr in each pixel pair. */
    PLANE_ORDER = 0x03020100,
};
enum { PITCH, X, Y, WIDTH, HEIGHT, SOURCE = XPP_STILL_SOURCE_INDEX, MEMORY_TYPE = XPP_STILL_MEM_TYPE_INDEX };

extern volatile unsigned char ui_mode;
extern volatile unsigned char input_aspect[];

/* The factor in hundredths, or 0 when stills are left as they are. */
static unsigned int factor(void)
{
    unsigned int ratio;
    if (ui_mode != REC_MODE) return 0;
    ratio = FM_CaptureFormats_geometry().desqueeze;
    return ratio > 100u ? ratio : 0;
}

/* 1 when the CPU reaches [address, address + bytes) as the same physical bytes, as Normal memory it
 * may read and write. */
static int identity_writable(unsigned int address, unsigned int bytes)
{
    struct FM_MemoryMapRun run;
    while (bytes) {
        if (!FM_MemoryMap_describe((const void *)address, bytes, &run) || !run.mapped || !run.normal ||
            !run.readable || !run.writable || run.physical != address || !run.bytes || run.bytes > bytes)
            return 0;
        address += run.bytes;
        bytes -= run.bytes;
    }
    return 1;
}

/* A window of a plane in memory the CPU may rewrite: flat, 4-byte aligned, even x and width. */
static int window_valid(const unsigned int *descriptor)
{
    unsigned int pitch = descriptor[PITCH], x = descriptor[X], y = descriptor[Y];
    unsigned int width = descriptor[WIDTH], height = descriptor[HEIGHT], source = descriptor[SOURCE];
    if (descriptor[MEMORY_TYPE] || !source || (source & 3u) || !pitch || pitch > XPP_STILL_MAX_PITCH ||
        !width || (width & 1u) || (x & 1u) || x > pitch || width > pitch - x || !height ||
        y > XPP_STILL_MAX_HEIGHT || height > XPP_STILL_MAX_HEIGHT - y)
        return 0;
    if (source > 0xffffffffu - pitch * 2u * (y + height)) return 0;
    return identity_writable(source + pitch * 2u * y, pitch * 2u * height);
}

static void stretch_preview(unsigned int *descriptor, unsigned char *plane, unsigned int ratio)
{
    struct stretch_preview plan = stretch_preview_plan(descriptor, ratio, input_aspect[0] == MODE_ASPECT_3_2);
    unsigned int frame = STRETCH_PREVIEW_HEIGHT * descriptor[PITCH] * 2u;
    if (!plan.output) return;
    /* The stock frame's rows. */
    FM_Caches_transferEnclosing(plane, frame, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    if (stretch_preview_apply(plane, descriptor, plan, PLANE_ORDER))
        FM_Caches_transferEnclosing(plane, frame, FM_CACHES_CLEAN, FM_CACHES_NONE);
}

static void stretch_encode(unsigned int *descriptor)
{
    unsigned int ratio = factor(), height, output, stride;
    unsigned char *plane;
    if (!ratio || !descriptor || !FM_StillJpeg_firstAttempt(descriptor) || !window_valid(descriptor)) return;
    plane = (unsigned char *)descriptor[SOURCE];
    if (descriptor[PITCH] == STRETCH_PREVIEW_WIDTH && descriptor[WIDTH] == STRETCH_PREVIEW_WIDTH) {
        stretch_preview(descriptor, plane, ratio);
        return;
    }
    height = descriptor[HEIGHT];
    if (descriptor[WIDTH] < MAIN_MIN_SIZE || height < MAIN_MIN_SIZE) return;
    output = FM_crop_reduced_height(height, ratio, 1);
    if (!output) return;
    stride = descriptor[PITCH] * 2u;
    plane += descriptor[Y] * stride;
    /* The stock plane's rows. */
    FM_Caches_transferEnclosing(plane, height * stride, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    if (!FM_crop_reduce_rows(plane + descriptor[X] * 2u, stride, descriptor[WIDTH], height, output)) return;
    FM_Caches_transferEnclosing(plane, output * stride, FM_CACHES_CLEAN, FM_CACHES_NONE);
    descriptor[HEIGHT] = output;
}

static void stretch_dimensions(unsigned int *width, unsigned int *height)
{
    unsigned int ratio = factor(), output;
    if (!ratio || *width < MAIN_MIN_SIZE || *height < MAIN_MIN_SIZE) return;
    output = FM_crop_reduced_height(*height, ratio, 1);
    if (output) *height = output;
}

static const struct FM_StillJpegStage stretch_stage = {stretch_encode, stretch_dimensions};

static void register_stretch_stage(void)
{
    (void)FM_StillJpeg_registerStage(&stretch_stage, STRETCH_PRIORITY);
}
FM_ON(FM_BootSettings, register_stretch_stage);
