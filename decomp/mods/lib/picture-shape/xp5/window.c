#include "../include/fm_jpeg_window.h"
#include "fm_still_plane.h"
#include "api.h"
#include "fm_event.h"
#include "fm_caches.h"
#include "fm_memory_copy.h"
#include "fm_crop_composition.h"
#include "fm_crop_jpeg.h"
#include "fm_crop_rows.h"
#include "fm_matte_inset.h"
#include "fm_still_jpeg.h"
#include "picture_shape_xp5_target.generated.h"
#include "x70mod.h"

FM_EVENT_DEFINE(FM_StillXP5WindowRequest);

static bool window(const FM_StillXP5Frame *main, struct FM_crop_rect rect, FM_StillXP5Frame *out)
{
    out->plane = 0;
    FM_StillXP5WindowRequest_emit(&(struct FM_StillXP5WindowRequest){main, rect, out});
    return out->plane != 0;
}

/* The stock 3:2 picture sizes, width then height: the encoder's profile
 * table rows that lib/encoder/xp5 hands a cropped plane's stock size to. */
static bool stock_size(unsigned int width, unsigned int height)
{
    for (unsigned int i = 0; i + 1 < PICTURE_SHAPE_XP5_STILL_SIZES_COUNT; i += 2)
        if (PICTURE_SHAPE_XP5_STILL_SIZES[i] == width && PICTURE_SHAPE_XP5_STILL_SIZES[i + 1] == height)
            return true;
    return false;
}

/* The encoder picks a stock profile for a stock 3:2 plane. The table
 * lives in a lazy stream. Refuse crops unless the selector is resident. */
static bool plan(const FM_StillXP5Frame *main, struct FM_CaptureFormatsGeometry g,
                 struct FM_crop_layout *crop, FM_StillXP5Frame *adjusted)
{
    if (!g.aspect_width && !g.aspect_height && g.zoom == 100 && !g.matte_border && g.desqueeze == 100)
        return false;
    unsigned int w = main->width_bytes / 2, h = main->height;
    if (!stock_size(w, h) ||
        *(const volatile uint32_t *)(uintptr_t)jpeg_profile_select != PICTURE_SHAPE_XP5_JPEG_PROFILE_ENTRY)
        return false;
    struct FM_crop_composition selection = {
        g.aspect_width, g.aspect_height, g.zoom, g.desqueeze, g.matte_border
    };
    if (!FM_crop_compose(w, h, (struct FM_crop_alignment){64, 8}, &selection, crop) ||
        (crop->window.width == w && crop->output_height == h) ||
        !window(main, crop->window, adjusted))
        return false;
    adjusted->height = crop->output_height;
    return true;
}

bool FM_StillXP5BeginWindow(const FM_StillXP5Frame *frame, const uint8_t *descriptor, FM_StillXP5View *view)
{
    FM_StillXP5Frame cropped, picture;
    struct FM_CaptureFormatsGeometry g = FM_CaptureFormats_geometry();
    if (!plan(frame, g, &view->crop, &cropped) ||
        !window(frame, view->crop.picture, &picture) ||
        !FM_StillJpeg_beginWindow(frame->width_bytes / 2, frame->height, cropped.width_bytes / 2, cropped.height))
        return false;

    /* Effects see the selected picture. Inset and row reduction run
     * after them, before the coherent plane returns to the encoder. */
    view->frame = picture;
    view->selection = g;
    view->source = (uint8_t *)(uintptr_t)frame->plane;
    view->bytes = frame->bytes;
    view->transform = g.matte_border || g.desqueeze > 100;
    uint8_t *copy = view->descriptor;
    __builtin_memcpy(copy, descriptor, sizeof view->descriptor);
    __builtin_memcpy(copy + PICTURE_SHAPE_XP5_PLANE_ADDRESS_OFFSET, &cropped.plane, sizeof cropped.plane);
    __builtin_memcpy(copy + PICTURE_SHAPE_XP5_PLANE_SIZE_OFFSET, &cropped.bytes, sizeof cropped.bytes);
    __builtin_memcpy(copy + PICTURE_SHAPE_XP5_PLANE_WIDTH_OFFSET, &cropped.width_bytes, sizeof cropped.width_bytes);
    __builtin_memcpy(copy + PICTURE_SHAPE_XP5_PLANE_HEIGHT_OFFSET, &cropped.height, sizeof cropped.height);
    return true;
}

/* The matte's scratch memory; 0 for a layout it refuses. */
static size_t matte_scratch(struct FM_crop_layout crop)
{
    struct FM_MatteInset inset;
    return FM_Matte_insetPlan(crop, &FM_Matte_bilinear, &inset) ? FM_Matte_insetScratch(&inset) : 0;
}

bool FM_StillXP5Transform(const FM_StillXP5View *view)
{
    const struct FM_CaptureFormatsGeometry *g = &view->selection;
    unsigned int stride = view->frame.stride;
    if (g->matte_border) {
        size_t bytes = matte_scratch(view->crop);
        if (!bytes || bytes > PICTURE_SHAPE_XP5_MAX_WORKSPACE)
            return false;
        void *scratch = malloc(bytes);
        if (!scratch)
            return false;
        bool ok = FM_Matte_inset(view->source, view->bytes, stride, view->crop, &FM_Matte_bilinear, g->matte_luma,
                                 scratch, bytes);
        free(scratch);
        if (!ok)
            return false;
    }
    struct FM_crop_rect r = view->crop.window;
    return g->desqueeze == 100 ||
           FM_crop_reduce_rows(view->source + r.top * stride + r.left * 2,
                               stride, r.width, r.height, view->crop.output_height);
}

static FM_StillXP5Frame primary(const uint8_t *shot)
{
    uint32_t selector = *(const uint32_t *)(shot + PICTURE_SHAPE_XP5_SHOT_PLANE_SELECTOR);
    return FM_StillXP5Decode(NULL, shot + (selector == 1 ? PICTURE_SHAPE_XP5_SHOT_ALTERNATE_PLANE
                                                        : PICTURE_SHAPE_XP5_SHOT_PRIMARY_PLANE));
}

void FM_StillXP5Preview(const uint8_t *context, const FM_StillXP5Frame *preview,
                         FM_StillXP5View *view)
{
    if (preview->secondary_selector || (preview->primary_selector != 1 && preview->primary_selector != 2))
        return;
    unsigned int width = preview->primary_selector == 1 ? 160 : 640;
    unsigned int height = width * 3 / 4, active = width * 27 / 40;
    if (preview->width_bytes != width * 2 || preview->height != height ||
        preview->stride != preview->width_bytes || preview->bytes != preview->stride * height ||
        preview->second_plane || !preview->plane || (preview->plane & 63u) ||
        preview->plane > UINT32_MAX - preview->bytes || !FM_StillXP5Packed422(preview->flags))
        return;
    FM_StillXP5Frame main = primary(context), adjusted;
    struct FM_crop_layout crop;
    struct FM_crop_rect r, area = {0, (height - active) / 2, width, active};
    struct FM_CaptureFormatsGeometry g = FM_CaptureFormats_geometry();
    /* Desqueeze alone preserves the stock embedded previews. */
    if (!plan(&main, g, &crop, &adjusted) ||
        (crop.window.width == main.width_bytes / 2 && crop.window.height == main.height) ||
        !FM_crop_preview(main.width_bytes / 2, main.height, crop.window, area, &r))
        return;
    void *base = (void *)(uintptr_t)preview->plane;
    /* The stock preview plane. */
    if (!FM_Caches_transferEnclosing(base, preview->bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE))
        return;
    /* Crop only touches the margins. A matte also resamples the
     * interior, so preserve the complete canvas through this encode. */
    view->preview = (struct FM_crop_preview_plane){base, width, height, r};
    unsigned int bytes = FM_crop_margin_bytes(view->preview);
    struct FM_crop_layout projected = {.window = r};
    if (g.matte_border) {
        if (!FM_crop_preview(main.width_bytes / 2, main.height, crop.picture, area, &projected.picture) ||
            !FM_crop_preview(main.width_bytes / 2, main.height, crop.photo, area, &projected.photo))
            return;
        size_t scratch = matte_scratch(projected);
        if (!scratch)
            return;
        bytes = preview->bytes + scratch;
    }
    if (!bytes || bytes > PICTURE_SHAPE_XP5_MAX_WORKSPACE)
        return;
    uint32_t *saved = malloc(bytes);
    if (!saved)
        return;
    if (g.matte_border) {
        memcpy(saved, base, preview->bytes);
        void *scratch = (uint8_t *)saved + preview->bytes;
        if (!FM_Matte_inset(base, preview->bytes, preview->stride, projected, &FM_Matte_bilinear,
                            g.matte_luma, scratch, bytes - preview->bytes)) {
            free(saved);
            return;
        }
        FM_crop_clear_margins(view->preview);
    } else if (!FM_crop_mask_margins(view->preview, saved, bytes)) {
        free(saved);
        return;
    }
    view->selection = g;
    view->saved = saved;
    FM_Caches_transferEnclosing(base, preview->bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
}

void FM_StillXP5RestorePreview(FM_StillXP5View *view)
{
    struct FM_crop_preview_plane p = view->preview;
    if (view->selection.matte_border)
        memcpy((void *)p.pixels, view->saved, p.width * p.height * 2);
    else
        FM_crop_restore_margins(p, view->saved);
    FM_Caches_transferEnclosing((void *)p.pixels, p.width * p.height * 2, FM_CACHES_CLEAN, FM_CACHES_NONE);
    free(view->saved);
}

static uint64_t write_exif(void *shot, const uint8_t *info, uint8_t *output, uint64_t extra)
{
    uint64_t rc = still_exif_build(shot, info, output, extra);
    if (!shot || !info || !output || *(const uint32_t *)(info + PICTURE_SHAPE_XP5_SECONDARY_SELECTOR_OFFSET) ||
        *(const uint32_t *)((const uint8_t *)shot + PICTURE_SHAPE_XP5_HEIF_OUTPUT_OFFSET) == 1)
        return rc;
    FM_StillXP5Frame main = primary(shot), adjusted;
    struct FM_crop_layout crop;
    struct FM_CaptureFormatsGeometry g = FM_CaptureFormats_geometry();
    if (!plan(&main, g, &crop, &adjusted))
        return rc;
    uint64_t address = *(const uint64_t *)(output + PICTURE_SHAPE_XP5_PLANE_ADDRESS_OFFSET);
    uint32_t size = *(const uint32_t *)(output + PICTURE_SHAPE_XP5_PLANE_SIZE_OFFSET);
    /* Only the header through the Exif directory is needed. Exclude
     * compressed data and never scan an unbounded output allocation. */
    if (size > 8192)
        size = 8192;
    if (!address || size < 20 || address > UINT32_MAX - size)
        return rc;
    uint8_t *header = (uint8_t *)(uintptr_t)address;
    /* The stock Exif output. */
    if (FM_Caches_transferEnclosing(header, size, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE) &&
        FM_capture_crop_set_exif_output(header, size, crop.window.width, crop.output_height,
                                            main.width_bytes / 2, main.height, g.zoom))
        FM_Caches_transferEnclosing(header, size, FM_CACHES_CLEAN, FM_CACHES_NONE);
    return rc;
}

FM_HOOK_CALL(still_exif_head, still_exif_build, 1, write_exif);
FM_HOOK_CALL(still_exif_head, still_exif_build, 2, write_exif);
FM_HOOK_CALL(still_exif_head, still_exif_build, 3, write_exif);
FM_HOOK_CALL(still_exif_head, still_exif_build, 4, write_exif);
