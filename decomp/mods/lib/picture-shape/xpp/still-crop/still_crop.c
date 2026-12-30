/* A still cropped to the selected proportion on X-Processor Pro (addresses: X-T20 2.11). An
 * added ratio keeps the camera's own aspect at 3:2, so development, shot
 * counts, AF and display see an ordinary 3:2 capture; this part crops only the
 * JPEG encoder's read of the developed picture.
 *
 * jpeg_encoder_program (0x1557684, seg6) programs the encoder from a
 * descriptor, once per image of a shot (graph board, 2026-11-02: thumbnail
 * 160x120, preview 320x240, main 6000x4000):
 *   +0x00 source pitch in pixels   -> 0xfffc8130 (0xc6e788)
 *   +0x04 x offset (multiple of 8) -> 0xfffc812c low half  (0xc6e6fc)
 *   +0x08 y offset                 -> 0xfffc812c high half
 *   +0x0c width, +0x10 height      -> 0xfffc8044 (height << 16 | width)
 *   +0x14 source address
 * The hook keeps the pitch and source and narrows the window to the ratio's
 * centred crop of the stock 3:2 size (16x8-aligned like the X70), for the
 * main picture of every IMAGE SIZE.
 *
 *
 * Exif: as on the X70, the stock metadata keeps the 3:2 size and this part
 * rewrites PixelXDimension/PixelYDimension (0xa002/0xa003). The firmware
 * builds the file's SOI and Exif APP1 (with the thumbnail and preview) in
 * front of the main picture before it encodes: the main destination (+0x18)
 * lies 0x13340 bytes after the file start, which is 4 KiB-aligned (graph
 * board, 2026-11-02: file 0xbed74000, destination 0xbed87340). The hook finds
 * that header below the destination (at most 256 KiB) and rewrites the two
 * values when they still hold the stock size; the file is saved after the
 * encodes.
 *
 * Preview: as on the X70, the preview follows the crop and the 160x120
 * thumbnail keeps its stock format. The X-T20's only preview is the 320x240
 * JPEG in the FPXR APP2 segments, encoded before the main picture from a
 * buffer that already letterboxes the 3:2 picture into rows 13..225 (graph
 * board, 2026-11-04: Y 0 and Cb/Cr 128 outside). When the camera's aspect is
 * 3:2 (INPUT eAspect, BKUP_ASPECT 1), the selected target adapter controls
 * the preview. X-T20 side crops pack the composition into the playback
 * window of the stock canvas. Full-width crops narrow the encoder window.
 * Stock sizes the FPXR segment from the encoded data.
 *
 * RAF: stock already writes the 0x115 RawImageAspectRatio hint {height,
 * width} from the camera's aspect (raf_info_prepare 0x166f348, switch
 * 0x166f6d4: halfwords +0x14/+0x16 of the info r2 and of its copy r3 when
 * set; xpro-lab aspect research). Its entry hook remembers both; the main
 * picture's encoder hook, which runs before the RAF is written, replaces the
 * pair with the selected ratio, as the X70 appends it. The RAW data stays
 * full-sensor.
 */
#include "x70mod.h"
#include "../../include/fm_picture_aspect.h"
#include "../../include/target/fm_picture_aspect_provider.h"
#include "fm_aspect_bounds.h"
#include "fm_event.h"
#include "fm_capture_crop.h"
#include "fm_hook.h"
#include "fm_jpeg_input.h"
#include "fm_encoded_exif.h"
#include "fm_aspect_preview.h"
#include "fm_still_run_events.h"

#pragma GCC target("general-regs-only")

typedef struct FM_StillJpegDescriptor encoder_descriptor;

/* L, M, S at 3:2 (seg5 size tables 0xf616d0/0xf61ffc, aspect 1). */
static const unsigned short sizes[3][2] = {{6000, 4000}, {4240, 2832}, {3008, 2000}};

enum { PREVIEW_WIDTH = 320, PREVIEW_HEIGHT = 240 };
extern volatile unsigned char input_aspect[];   /* INPUT eAspect, the applied aspect */

volatile unsigned int xt20_capture_crops;
volatile unsigned int xt20_capture_preview_crops;
volatile encoder_descriptor xt20_capture_preview;
volatile unsigned int xt20_capture_exif_rewrites;
volatile encoder_descriptor xt20_capture_last;

/* The {height, width} hint halfwords of the current shot's RAF info and copy. */
static unsigned short *raf_ratio[2];

int raf_info_prepare_hook(unsigned int *args)
{
    if (!FM_StillCrop_recordsRaf()) return 0;
    raf_ratio[0] = args[2] ? (unsigned short *)(args[2] + 0x14) : 0;
    raf_ratio[1] = args[3] ? (unsigned short *)(args[3] + 0x14) : 0;
    return 0;
}

FM_HOOK_ENTRY_ARGS(raf_info_prepare, raf_info_prepare_hook);

/* The 320x240 preview: the ratio's centred crop of the letterboxed 3:2 picture. */
static void crop_preview(encoder_descriptor *descriptor, struct FM_PictureAspect ratio)
{
    if (input_aspect[0] != FM_CAMERA_ASPECT_3_2 || ratio.width * 2 == ratio.height * 3) return;
    if (!FM_AspectPreview_crop(descriptor, ratio)) return;
    xt20_capture_preview = *descriptor;
    ++xt20_capture_preview_crops;
}

/* The photo's frame for metering (lib/metering/xpp's crop fold): the camera's
 * 3:2 picture before the selected aspect's centred crop, with the digital
 * teleconverter left out, as on the X70. This part provides it to
 * the AE grid; an image without it keeps stock metering. */
/* The proportion of the picture being encoded, and whether it is a RAW
 * conversion's: that one keeps the photo's own and crops its main picture. */
static bool encoded_aspect(struct FM_PictureAspect *ratio)
{
    uint16_t width, height;
    bool conversion = false;
    *ratio = FM_PictureShape_aspect();
    FM_StillConversionAspectAsked_emit(&(struct FM_StillConversionAspectAsked){&width, &height, &conversion});
    if (conversion)
        *ratio = (struct FM_PictureAspect){.width = width, .height = height};
    return conversion;
}

void FM_capture_crop_current(struct FM_capture_crop *capture)
{
    struct FM_PictureAspect ratio = FM_PictureShape_aspect();
    capture->zoom_numerator = 1;
    capture->zoom_denominator = 1;
    capture->aspect_width = ratio.width;
    capture->aspect_height = ratio.height;
}

static int main_crop(unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                     struct FM_PictureAspect ratio, struct FM_crop_rect *bounds)
{
    unsigned int i;
    if (!FM_StillCrop_taking()) return 0;
    if (x || y) return 0;
    for (i = 0; i < sizeof sizes / sizeof *sizes; ++i)
        if (width == sizes[i][0] && height == sizes[i][1])
            return FM_aspect_encoder_window(bounds, ratio.width, ratio.height, width, height);
    return 0;
}

bool FM_StillCrop_savedWindow(uint32_t x, uint32_t y, uint32_t width, uint32_t height, FM_StillRect *saved)
{
    struct FM_crop_rect bounds;
    struct FM_PictureAspect ratio;
    (void)encoded_aspect(&ratio);
    if (!main_crop(x, y, width, height, ratio, &bounds)) return false;
    *saved = (FM_StillRect){bounds.left, bounds.top, bounds.width, bounds.height};
    return true;
}

static void saved_window(const struct FM_StillSavedWindowAsked *asked)
{
    if (FM_StillCrop_savedWindow(asked->x, asked->y, asked->width, asked->height, asked->saved))
        *asked->answered = true;
}
FM_ON(FM_StillSavedWindowAsked, saved_window);

static void jpeg_encoder_callback(struct FM_StillJpegCall *call)
{
    encoder_descriptor *descriptor = call->descriptor;
    const encoder_descriptor *input = &call->input;
    struct FM_crop_rect bounds;
    unsigned int i, rewritten;
    struct FM_PictureAspect ratio;
    const bool conversion = encoded_aspect(&ratio);
    if (!descriptor) return;
    if (!FM_StillCrop_inRec()) return;
    if (!FM_StillCrop_recordsRaf()) raf_ratio[0] = raf_ratio[1] = 0;
    if (input->pitch == PREVIEW_WIDTH && input->width == PREVIEW_WIDTH &&
        input->height == PREVIEW_HEIGHT) {
        if (!input->x && !input->y) crop_preview(descriptor, ratio);
        return;
    }
    if (conversion) return;
    if (!main_crop(input->x, input->y, input->width, input->height, ratio, &bounds)) return;
    rewritten = FM_PictureMetadata_rewriteDimensions(input->destination,
            input->width, input->height, bounds.width, bounds.height);
    /* Keep the JPEG and its metadata together if this is an unfamiliar path. */
    if (rewritten != 2 && FM_StillCrop_needsExif()) return;
    if (rewritten == 2)
        ++xt20_capture_exif_rewrites;
    (void)FM_PictureMetadata_moveFocusPixel(input->destination, -(int)bounds.left,
                                               -(int)bounds.top, bounds.width, bounds.height);
    for (i = 0; i < 2; ++i)
        if (raf_ratio[i]) {
            raf_ratio[i][0] = (unsigned short)ratio.height;
            raf_ratio[i][1] = (unsigned short)ratio.width;
            raf_ratio[i] = 0;
        }
    descriptor->x = bounds.left;
    descriptor->y = bounds.top;
    descriptor->width = bounds.width;
    descriptor->height = bounds.height;
    xt20_capture_last = *descriptor;
    ++xt20_capture_crops;
}

static void register_encoder_callback(void)
{
    (void)FM_StillJpeg_registerInput(jpeg_encoder_callback, 100);
}
FM_ON(FM_BootSettings, register_encoder_callback);
