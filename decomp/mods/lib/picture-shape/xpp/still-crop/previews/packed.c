/* X-T20 playback accepts the stock-width preview canvas. Narrow encoder
 * windows can display corrupt data before main-image decode; preserve the
 * canvas and pack the primary's composition into the window playback reads.
 * Stock descriptor/lifetime evidence: packed.md. */
#pragma GCC target("general-regs-only")

#include "fm_aspect_bounds.h"
#include "fm_aspect_preview.h"
#include "fm_aspect_preview_picture.h"
#include "fm_hook.h"
#include "x70_spare_memory.h"
#include "xpp_cpu_mapping.h"
#include "fm_xpp_graphics_lease.h"

extern volatile unsigned char input_aspect[];
extern unsigned int *volatile xpp_l1_table_ptr;
enum { PREVIEW_WIDTH = 320, PREVIEW_HEIGHT = 240, PREVIEW_PITCH_BYTES = PREVIEW_WIDTH * 2 };
static uint32_t *quarantined;
volatile unsigned int FM_AspectPreview_packs, FM_AspectPreview_refusals;
volatile unsigned int FM_AspectPreview_releaseRefusals;

struct still_encode_source {
    unsigned int format, pixels, unknown_08, pitch_bytes, width_bytes, height;
};

struct still_encode_shot {
    unsigned char unknown_00[0x70];
    struct still_encode_source primary;
    unsigned char unknown_88[0xe0 - 0x88];
    struct still_encode_source preview;
    unsigned char unknown_f8[0xfc - 0xf8];
    struct still_encode_source alternate_primary;
    unsigned char unknown_114[XPP_CAPTURE_KIND_OFFSET - 0x114];
    unsigned char capture_kind;
    unsigned char after_capture_kind[XPP_CAPTURE_FLAGS_OFFSET - XPP_CAPTURE_KIND_OFFSET - 1];
    unsigned int capture_flags;
};
_Static_assert(__builtin_offsetof(struct still_encode_shot, capture_kind) == XPP_CAPTURE_KIND_OFFSET,
               "XPP preview capture kind offset");
_Static_assert(__builtin_offsetof(struct still_encode_shot, capture_flags) == XPP_CAPTURE_FLAGS_OFFSET,
               "XPP preview capture flags offset");

int FM_AspectPreview_crop(struct FM_StillJpegDescriptor *descriptor,
                          struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!FM_aspect_bounds(&bounds, ratio.width, ratio.height, 320, 208, 16, 8)) return 0;
    if (bounds.width != 320) return 1; /* private packed source; stock canvas */
    descriptor->y = 15 + bounds.top;
    descriptor->height = bounds.height;
    return 1;
}

struct preview_encode_request {
    const unsigned int *args;
    const struct still_encode_source *source;
};

void FM_AspectPreview_encode_hook_stock(void);
static unsigned int encode_preview(void *context, const uint32_t *pixels)
{
    const struct preview_encode_request *request = context;
    const unsigned int *args = request->args;
    struct still_encode_source copy = *request->source;
    copy.pixels = (unsigned int)pixels;
    return FM_ENTRY_ARGS_STOCK(FM_AspectPreview_encode_hook,
        unsigned int (unsigned int, unsigned int, const struct still_encode_source *,
                      unsigned int, unsigned char *, unsigned int *))
        (args[0], args[1], &copy, args[3], (unsigned char *)args[4], (unsigned int *)args[5]);
}

int FM_AspectPreview_encode_hook(unsigned int *args)
{
    const unsigned char *request = (const unsigned char *)args[1];
    const struct still_encode_shot *shot = (const struct still_encode_shot *)args[0];
    const struct still_encode_source *source = (const struct still_encode_source *)args[2];
    const struct still_encode_source *primary;
    uint32_t *storage;
    unsigned int width, height, result;
    const unsigned int *l1 = xpp_l1_table_ptr;
    struct FM_StillJpegRectangle input, output;
    FM_StillRect crop;
    if (!request || request[0] != 2 || !shot || source != &shot->preview ||
        input_aspect[0] != 1 ||
        source->pitch_bytes != PREVIEW_PITCH_BYTES || source->width_bytes != PREVIEW_PITCH_BYTES ||
        source->height != PREVIEW_HEIGHT ||
        !source->pixels) return 0;

    /* The normal preview's primary source follows the stock descriptor
     * selection documented in packed.md. */
    primary = &shot->primary;
    if (request[1] == 2 && shot->capture_kind != 0x19 && shot->capture_kind != 0x1a &&
        !(shot->capture_flags & 0x400u))
        primary = &shot->alternate_primary;
    width = primary->width_bytes / 2;
    height = primary->height;
    if (!FM_StillCrop_savedWindow(0, 0, width, height, &crop) || crop.width == width ||
        !FM_AspectPreview_picture(width, height, &crop, &input, &output)) return 0;

    /* Admission is nonblocking. On pressure, keep the untouched stock preview
     * rather than a narrow encoder window. No stock buffer is ever written. */
    if ((source->pixels & 3u) || ((unsigned int)l1 & 0x3fffu) ||
        (unsigned int)l1 < XPP_PREVIEW_L1_MIN || (unsigned int)l1 >= XPP_PREVIEW_L1_END ||
        !FM_XppCpu_identityNormalRange(l1, source->pixels, PREVIEW_PITCH_BYTES * PREVIEW_HEIGHT)) {
        ++FM_AspectPreview_refusals;
        return 0;
    }
    storage = quarantined ? 0 : x70_spare_memory_reserve(PREVIEW_PITCH_BYTES * PREVIEW_HEIGHT, 64u);
    if (!storage) { ++FM_AspectPreview_refusals; return 0; }
    /* The normal preview producer publishes both CPU-filled bars and resize
     * output before this call. Only the original shot+0xe0 descriptor qualifies.
     * Read that published source without modifying its cache state. */
    const uint32_t *pixels = (const uint32_t *)source->pixels;
    const struct FM_StillJpegCanvas canvas = {PREVIEW_WIDTH, PREVIEW_HEIGHT, PREVIEW_PITCH_BYTES / 4};
    struct preview_encode_request encode_request = {args, source};
    /* Stock publishes CPU writes before JPEG start, then waits for completion.
     * Both the descriptor copy and the lease remain live through that wait. */
    result = FM_Still_cropResizeJpeg(pixels, storage, &canvas, pixels[0],
                                    &input, &output, encode_preview, &encode_request);
    ++FM_AspectPreview_packs;
    if (FM_XppGraphics_releaseLease(storage)) {
        quarantined = storage;
        ++FM_AspectPreview_releaseRefusals;
    }
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(preview_jpeg_encode_wait, FM_AspectPreview_encode_hook);

/* The body crops wherever stock hands the encoder a main picture. */
bool FM_StillCrop_inRec(void) { return true; }
bool FM_StillCrop_taking(void) { return true; }
bool FM_StillCrop_recordsRaf(void) { return true; }
bool FM_StillCrop_needsExif(void) { return false; }
