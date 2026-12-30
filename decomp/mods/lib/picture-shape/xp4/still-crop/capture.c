/* The still cropped to the selected proportion on the X-T3 5.11 and the X-Pro3 2.00 (whose numbers differ where
 * still_crop.h says; the addresses below are the X-T3's), as on the X70 and the X-T20: an added ratio
 * keeps the camera's own aspect at 3:2, so development, shot counts, AF and display see an
 * ordinary 3:2 capture, and the mod crops only the JPEG encoder's read of the developed picture.
 * Everything here acts only while the native aspect is 3:2 (input_aspect, MODE_ASPECT_3_2); at a
 * native 16:9 or 1:1 IMAGE SIZE the capture stays stock.
 *
 * The capture sizes, the codec size and resource tables and the permissions stay stock: the
 * codec's resource selector (bank 2 0x394fe30) spins on a size it does not list.
 *
 * Encoder: jpeg_encoder_program programs the encoder at 0xfffa0000 from a descriptor once per
 * image of a shot, and lib/encoder/xp4 runs this part's stage (priority 100, before the stretch's)
 * on it (crop.c has its first words). The still job builder leaves x and y at 0 and
 * puts the row gap into the pitch; the stage narrows a full-frame window over a stock 3:2 size
 * (crop.c) to the ratio's centered crop. The encoder writes its SOF from the window. A shot
 * encodes the 160x120 thumbnail, the 320x240 preview and the main picture, in that order
 * (descriptors 0x2e75ed0, 0x2e75ff0 and 0x2e75dc0, programmed from the codec overlay's 0x394e804;
 * emulator, 2026-11-12). As on the X-T20 the preview follows the crop: its frame letterboxes the
 * 3:2 picture, and the stage narrows its window to the ratio's crop of that picture (crop.c). The
 * thumbnail keeps its stock format, as on the X70 and the X-T20. Other sizes and windows already
 * offset stay stock.
 *
 * Exif: still_header_build fills the Exif record with exif_record_fill, whose PixelXDimension and
 * PixelYDimension (0xa002/0xa003, LONG) are record+0x2a0/+0x2a4, before the serializer writes
 * them. After the stock fill the stage gives the two values the crop's size when they hold
 * a stock 3:2 size (crop.c), the condition the encoder stage crops on. Patching the record does not
 * depend on whether the header is built before or after the encode.
 *
 * RAF: raf_info_build calls raf_info_prepare, which writes the RawImageAspectRatio hint (tag
 * 0x115) {height, width} from the capture aspect (ctx+0x37e; 1 writes {2, 3}) to info(r2)+0x14
 * and, when r3 is set, to its copy at r3+0x14, as the X-T20's does. A call hook runs it, then
 * gives both pairs the added ratio (crop.c), as the X70 appends it. The RAW data stays
 * full-sensor. This also runs in the still's header build, so it does not depend on the encode's
 * order. Unverified: that this pair is what the X-T3 writes as tag 0x115 (static analysis only). */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_event.h"
#include "fm_jpeg_stages.h"
#include "still_crop.h"
#include "fm_still_run_events.h"

enum { MODE_ASPECT_3_2 = 1 };                     /* INPUT eAspect */
extern volatile unsigned char input_aspect[];

static void aspect_encode(unsigned int *descriptor)
{
    struct aspect_encoder_window *window = (struct aspect_encoder_window *)descriptor;
    struct FM_PictureAspect ratio = FM_PictureShape_aspect();
    if (input_aspect[0] == MODE_ASPECT_3_2 && !aspect_crop_window(window, ratio))
        aspect_crop_preview(window, ratio);
}

static void aspect_exif_dimensions(unsigned int *width, unsigned int *height)
{
    if (input_aspect[0] == MODE_ASPECT_3_2)
        aspect_crop_dimensions(width, height, FM_PictureShape_aspect());
}

/* Before the stretch (../stretched-still, priority 300), which reduces the height of the crop. */
enum { ASPECT_ENCODER_PRIORITY = 100 };

static const struct FM_StillJpegStage aspect_stage = {aspect_encode, aspect_exif_dimensions};

static void register_aspect_stage(void)
{
    (void)FM_StillJpeg_registerStage(&aspect_stage, ASPECT_ENCODER_PRIORITY);
}
FM_ON(FM_BootSettings, register_aspect_stage);

/* The saved window of a main still for lib/still-passes/xpp: the encoder window the stage above applies
 * (crop.c), so film borders and the date stamp lay out on the saved picture. */
static void saved_window(const struct FM_StillSavedWindowAsked *asked)
{
    if (input_aspect[0] == MODE_ASPECT_3_2 &&
        aspect_crop_source(asked->x, asked->y, asked->width, asked->height, FM_PictureShape_aspect(), asked->saved))
        *asked->answered = true;
}
FM_ON(FM_StillSavedWindowAsked, saved_window);

extern void raf_info_prepare(unsigned int context, unsigned int a1, unsigned short *info, unsigned short *copy,
                             unsigned int a4, unsigned int a5);
extern char raf_info_build[];

void aspect_raf_info_prepare(unsigned int context, unsigned int a1, unsigned short *info, unsigned short *copy,
                             unsigned int a4, unsigned int a5)
{
    struct FM_PictureAspect ratio = FM_PictureShape_aspect();
    raf_info_prepare(context, a1, info, copy, a4, a5);
    if (input_aspect[0] != MODE_ASPECT_3_2) return;
    if (info) aspect_crop_hint(info + 10, ratio);
    if (copy) aspect_crop_hint(copy + 10, ratio);
}

FM_HOOK_BL((unsigned int)&raf_info_build + 0x80, aspect_raf_info_prepare);
