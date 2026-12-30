/* Crop request of the X-T20 RAW conversion's developed JPEG.
 *
 * The stock RAW CONVERSION encodes its 160x120 thumbnail, 320x240 preview and
 * 6000x4000 main picture through jpeg_encoder_program, the descriptor path
 * aspect-ratio's capture crop hooks. In PLAY only, the main picture's
 * descriptor is narrowed to the rounded request window and its Exif pixel
 * dimensions are rewritten, as aspect-ratio does at capture; the thumbnail
 * and preview keep their stock descriptors. The request is published by the
 * UI task and read by the compression task through a sequence counter. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_raw_crop.h"
#include "../../still-passes/xpp/include/xpp_conversion_cache.h"
#include "crop.h"
#include "output.h"

#pragma GCC target("general-regs-only")

enum { PLAY = 4, RECORD_CLASS = 0x28, CONVERSION_CLASS = 9 };

/* Only the RAW converter's own record class: another PLAY encode (RESIZE,
 * a mod's crop file) never takes a request left from the last conversion. */
extern const volatile unsigned char playback_raw_record[];

extern const volatile unsigned char ui_mode;

static unsigned int crop_sequence;
static unsigned int crop_xy;
static unsigned int crop_wh;

volatile unsigned int FM_Xt20Raw_crops_applied;
volatile unsigned int FM_Xt20Raw_crop_exif_rewrites;
volatile unsigned int FM_Xt20Raw_turn_exif_rewrites;

void FM_Xt20Raw_setCrop(const struct FM_RawDevelopCrop *crop)
{
    unsigned int sequence = __atomic_load_n(&crop_sequence, __ATOMIC_RELAXED);
    unsigned int xy = 0, wh = 0;
    if (crop) {
        xy = (unsigned int)crop->x | (unsigned int)crop->y << 16;
        wh = (unsigned int)crop->w | (unsigned int)crop->h << 16;
    }
    __atomic_store_n(&crop_sequence, sequence + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&crop_xy, xy, __ATOMIC_RELAXED);
    __atomic_store_n(&crop_wh, wh, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&crop_sequence, sequence + 2u, __ATOMIC_SEQ_CST);
}

/* Straighten angle (half-degrees) of the next developments, published by
 * the editor host and read once per conversion by the rotation pass in
 * still-passes/xpp/raw-conversion. */
static volatile int straighten_half_degrees;

void FM_Xt20Raw_setStraighten(int half_degrees)
{
    __atomic_store_n(&straighten_half_degrees, half_degrees, __ATOMIC_RELEASE);
}

int FM_Xt20Raw_straighten(void)
{
    return __atomic_load_n(&straighten_half_degrees, __ATOMIC_ACQUIRE);
}

/* Turn request of the next developments: bits 0..1 quarter turns clockwise,
 * bit 2 the viewed left-right mirror. */
static volatile unsigned int turn_request;
/* The selected RAF's Exif orientation (1..8), captured when stock parses it. */
static volatile unsigned int source_orientation;

void FM_Xt20Raw_setTurn(unsigned int quarter_turns_clockwise, int mirror)
{
    __atomic_store_n(&turn_request,
                     (quarter_turns_clockwise & 3u) | (mirror ? 4u : 0u), __ATOMIC_RELEASE);
}

unsigned int FM_Xt20Raw_turn(void)
{
    return __atomic_load_n(&turn_request, __ATOMIC_ACQUIRE) & 3u;
}

int FM_Xt20Raw_mirror(void)
{
    return (__atomic_load_n(&turn_request, __ATOMIC_ACQUIRE) & 4u) != 0;
}

int FM_Xt20Raw_mirrorVertical(void)
{
    return FM_RawDevelop_turnMirrorVertical(FM_Xt20Raw_sourceOrientation());
}

void FM_Xt20Raw_setSourceOrientation(unsigned int orientation)
{
    __atomic_store_n(&source_orientation,
                     orientation >= 1u && orientation <= 8u ? orientation : 0u, __ATOMIC_RELEASE);
}

unsigned int FM_Xt20Raw_sourceOrientation(void)
{
    unsigned int value = __atomic_load_n(&source_orientation, __ATOMIC_ACQUIRE);
    return value >= 1u && value <= 8u ? value : 1u;
}

/* RAW CONVERSION save output request (size/quality of the next saved JPEG).
 * Read by still-passes/xpp/raw-conversion when stock builds its conversion
 * record; the request is cleared with the crop/straighten requests. */
enum { OUTPUT_REQUEST_ACTIVE = 0x10000u };
static volatile unsigned int output_request;

void FM_Xt20Raw_setOutput(unsigned int size, unsigned int quality)
{
    struct FM_Xt20RawOutputFields fields;
    unsigned int word = 0;
    if (FM_Xt20Raw_outputFields(size, quality, &fields))
        word = OUTPUT_REQUEST_ACTIVE | fields.size_index | (fields.quality_code << 8);
    __atomic_store_n(&output_request, word, __ATOMIC_RELEASE);
}

int FM_Xt20Raw_outputRequest(unsigned int *size_index, unsigned int *quality_code)
{
    unsigned int word = __atomic_load_n(&output_request, __ATOMIC_ACQUIRE);
    if (!(word & OUTPUT_REQUEST_ACTIVE)) return 0;
    if (size_index) *size_index = word & 3u;
    if (quality_code) *quality_code = (word >> 8) & 1u;
    return 1;
}

static int converting(void)
{
    return ui_mode == PLAY && playback_raw_record[RECORD_CLASS] == CONVERSION_CLASS;
}

int FM_Xt20Raw_conversionRatio(unsigned short *width, unsigned short *height)
{
    if (!converting()) return 0;
    *width = 3;
    *height = 2;
    return 1;
}

#ifdef XPP_STILL_RAW_EDITOR
#include "fm_encoded_exif.h"
#include "fm_jpeg_input.h"

static int load_crop(struct FM_RawDevelopCrop *crop)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 1000000u; ++attempt) {
        unsigned int sequence = __atomic_load_n(&crop_sequence, __ATOMIC_SEQ_CST);
        unsigned int xy, wh;
        if (sequence & 1u) continue;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        xy = __atomic_load_n(&crop_xy, __ATOMIC_RELAXED);
        wh = __atomic_load_n(&crop_wh, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (__atomic_load_n(&crop_sequence, __ATOMIC_SEQ_CST) != sequence) continue;
        if (!xy && !wh) return 0;
        crop->x = (uint16_t)xy;
        crop->y = (uint16_t)(xy >> 16);
        crop->w = (uint16_t)wh;
        crop->h = (uint16_t)(wh >> 16);
        return 1;
    }
    return 0;
}

/* L, M, S at 3:2, the stock main-picture sizes (as aspect-ratio capture). */
static const unsigned short stock_sizes[3][2] = {{6000, 4000}, {4240, 2832}, {3008, 2000}};

static int stock_main_size(unsigned int width, unsigned int height)
{
    unsigned int i;
    for (i = 0; i < sizeof stock_sizes / sizeof *stock_sizes; ++i)
        if (width == stock_sizes[i][0] && height == stock_sizes[i][1]) return 1;
    return 0;
}

static void crop_encoder(struct FM_StillJpegCall *call)
{
    struct FM_StillJpegDescriptor *descriptor = call->descriptor;
    const struct FM_StillJpegDescriptor *input = &call->input;
    struct FM_RawDevelopCrop crop;
    struct FM_RawDevelopCropRect window;
    if (!descriptor || !converting()) return;
    if (input->x || input->y || !stock_main_size(input->width, input->height)) return;
    unsigned int turns = FM_Xt20Raw_turn();
    if (turns) {
        unsigned int own = FM_Xt20Raw_sourceOrientation();
        unsigned int orientation = FM_RawDevelop_turnOrientation(own, turns);
        if (orientation && orientation != own &&
            FM_PictureMetadata_rewriteOrientation(input->destination, own, orientation) == 2)
            ++FM_Xt20Raw_turn_exif_rewrites;
    }
    if (!load_crop(&crop)) return;
    if (!FM_RawDevelop_cropRect(&crop, input->width, input->height, &window)) return;
    /* The development's FocusPixel counts in the full 3:2 picture. */
    (void)FM_PictureMetadata_moveFocusPixel(input->destination, -(int)window.x,
                                               -(int)window.y, window.w, window.h);
    if (FM_PictureMetadata_rewriteDimensions(input->destination, input->width,
                                                    input->height, window.w, window.h) == 2)
        ++FM_Xt20Raw_crop_exif_rewrites;
    descriptor->x = window.x;
    descriptor->y = window.y;
    descriptor->width = window.w;
    descriptor->height = window.h;
    ++FM_Xt20Raw_crops_applied;
}

static void register_encoder(void)
{
    (void)FM_StillJpeg_registerInput(crop_encoder, 150);
}
FM_ON(FM_BootSettings, register_encoder);
#endif
