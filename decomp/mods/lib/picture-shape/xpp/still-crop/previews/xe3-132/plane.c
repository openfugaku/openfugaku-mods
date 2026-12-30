#include "fm_aspect_bounds.h"
#include "fm_aspect_preview.h"
#include "fm_aspect_preview_picture.h"
#include "xpp_cpu_mapping.h"
#include "x70mod.h"

#pragma GCC target("general-regs-only")

enum {
    NORMAL_CAPTURE = 0x21, SHOT_KIND = 0x354, SHOT_PRIMARY = 0x70, SHOT_PREVIEW = 0xc4,
    PREVIEW_KIND = 2, NORMAL_PREVIEW = 1, CARRIER_3_2 = 1, REC = 3,
    PREVIEW_WIDTH = 320, PREVIEW_HEIGHT = 240, PITCH_BYTES = PREVIEW_WIDTH * 2,
    PREVIEW_BYTES = PITCH_BYTES * PREVIEW_HEIGHT
};

struct capture_plane {
    unsigned int format, pixels, bytes, pitch_bytes, width_bytes, height, flags;
};

extern const volatile unsigned char input_aspect[], ui_mode;
extern unsigned int *volatile xpp_l1_table_ptr;
static unsigned int packed_preview[PREVIEW_BYTES / sizeof(unsigned int)]
    X70_DATA_REGION_ZERO(xe3_aspect_preview) __attribute__((aligned(64)));
static X70_SHARED unsigned int preview_busy;
volatile unsigned int FM_Xe3Aspect_previewPacks, FM_Xe3Aspect_previewRefusals;

int FM_AspectPreview_crop(struct FM_StillJpegDescriptor *descriptor,
                          struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!FM_aspect_bounds(&bounds, ratio.width, ratio.height, PREVIEW_WIDTH, 208, 16, 8) ||
        bounds.width != PREVIEW_WIDTH) return 0;
    descriptor->y = 15 + bounds.top;
    descriptor->height = bounds.height;
    return 1;
}

static int normal_preview(const unsigned char *shot, const unsigned char *kind,
                           const struct capture_plane *plane)
{
    return shot && kind && plane == (const void *)(shot + SHOT_PREVIEW) &&
        ui_mode == REC && input_aspect[0] == CARRIER_3_2 && shot[SHOT_KIND] == NORMAL_CAPTURE &&
        kind[0] == PREVIEW_KIND && kind[1] == NORMAL_PREVIEW &&
        plane->format == 0 && plane->bytes == PREVIEW_BYTES && plane->height == PREVIEW_HEIGHT &&
        plane->pitch_bytes == PITCH_BYTES && plane->width_bytes == PITCH_BYTES &&
        plane->pixels && !(plane->pixels & 3u);
}

/* The verified X-E3 data region uses 64 KiB XN large pages through
 * 0x02ffffff and an XN section above that.
 * The stock source check handles sections; inspect every 4 KiB descriptor
 * of the owned destination because the small-page table repeats large-page
 * entries in sixteen slots and DMA needs the whole plane to be identity mapped. */
static int preview_destination_mapped(const unsigned int *l1)
{
    unsigned int start = (unsigned int)packed_preview, end = start + PREVIEW_BYTES;
    unsigned int address;
    if (start < 0x02f70000u || end > 0x03100000u) return 0;
    for (address = start & ~0xfffu; address < end; address += 0x1000u) {
        unsigned int first = l1[address >> 20];
        if (address >= 0x03000000u) {
            if (first != 0x03014c16u) return 0;
        } else {
            const unsigned int *l2;
            if (first != 0x0008dc01u) return 0;
            l2 = (const unsigned int *)(first & ~0x3ffu);
            if (l2[(address >> 12) & 0xffu] != ((address & ~0xffffu) | 0xc435u)) return 0;
        }
    }
    return 1;
}

/* The normal preview plane is published by the stock scaler and letterbox
 * producer before this synchronous call. The JPEG submission publishes
 * the new source to the encoder; the private plane and stack descriptor
 * stay live until completion. A busy slot leaves that shot's preview stock. */
void FM_Xe3Aspect_preview_hook_stock(void);
int FM_Xe3Aspect_preview_hook(unsigned int *args)
{
    const unsigned char *shot = (const void *)args[0], *kind = (const void *)args[1];
    const struct capture_plane *source = (const void *)args[2], *primary;
    const unsigned int *l1 = xpp_l1_table_ptr;
    struct capture_plane copy;
    struct FM_StillJpegRectangle input, output;
    FM_StillRect crop;
    unsigned int width;
    if (!normal_preview(shot, kind, source)) return 0;
    primary = (const void *)(shot + SHOT_PRIMARY);
    width = primary->width_bytes / 2;
    if (primary->format != 1 || primary->pitch_bytes != primary->width_bytes ||
        !FM_StillCrop_savedWindow(0, 0, width, primary->height, &crop) || crop.width == width ||
        !FM_AspectPreview_picture(width, primary->height, &crop, &input, &output)) return 0;
    if ((unsigned int)l1 != 0x0010c000u ||
        !FM_XppCpu_identityNormalRange(l1, source->pixels, PREVIEW_BYTES) ||
        !preview_destination_mapped(l1) ||
        __atomic_exchange_n(&preview_busy, 1u, __ATOMIC_ACQ_REL)) {
        __atomic_add_fetch(&FM_Xe3Aspect_previewRefusals, 1u, __ATOMIC_RELAXED);
        return 0;
    }
    const struct FM_StillJpegCanvas canvas = {PREVIEW_WIDTH, PREVIEW_HEIGHT, PITCH_BYTES / 4};
    FM_Still_packCrop((const uint32_t *)source->pixels, (uint32_t *)packed_preview, &canvas,
                      ((const uint32_t *)source->pixels)[0], &input, &output);
    copy = *source;
    copy.pixels = (unsigned int)packed_preview;
    args[0] = FM_ENTRY_ARGS_STOCK(FM_Xe3Aspect_preview_hook,
        unsigned int (const unsigned char *, const unsigned char *, const struct capture_plane *,
                      void *, unsigned char *, void *))
        (shot, kind, &copy, (void *)args[3], (unsigned char *)args[4], (void *)args[5]);
    __atomic_store_n(&preview_busy, 0u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&FM_Xe3Aspect_previewPacks, 1u, __ATOMIC_RELAXED);
    return 1;
}

FM_HOOK_ENTRY_ARGS(preview_jpeg_encode_wait, FM_Xe3Aspect_preview_hook);

/* The body qualified the crop only for a shot taken in REC at stock's 3:2, with its RAW input
 * read, and only where the EXIF size is rewritten with it. */
extern const volatile unsigned char input_ccd_raw[];
bool FM_StillCrop_inRec(void) { return ui_mode == REC; }
bool FM_StillCrop_taking(void) { return ui_mode == REC && input_aspect[0] == CARRIER_3_2; }
bool FM_StillCrop_recordsRaf(void) { return FM_StillCrop_taking() && input_ccd_raw[0]; }
bool FM_StillCrop_needsExif(void) { return true; }
