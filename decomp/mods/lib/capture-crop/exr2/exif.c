#include "api.h"
#include "x70mod.h"
#include "fm_capture_crop_target.h"
#include "fm_crop_jpeg.h"
#include "media/exif.h"
#include "media/image_work.h"

/* Last saved-JPEG attempt: 1 full frame, 2 written, 3 unsupported header. */
X70_SHARED volatile unsigned int FM_capture_crop_exif_status, FM_capture_crop_exif_aspect;

static int capture_crop_exif(unsigned char *output, struct exif_source *primary,
                            struct exif_source *secondary, struct exif_source *maker,
                            struct exif_source *thumbnail, struct exif_source *extra,
                            unsigned short format, unsigned int option)
{
    struct FM_capture_crop capture;
    struct FM_crop_rectangle crop;
    int size;
    size = metadata_write_exif_header(output, primary, secondary, maker,
                                          thumbnail, extra, format, option);
    FM_capture_crop_current(&capture);
    FM_capture_crop_exif_aspect = capture.aspect_width | (capture.aspect_height << 16);
    FM_capture_crop_exif_status = 1;
    if (size > 0 && FM_capture_crop_bounds(&capture, FM_CAPTURE_CROP_WIDTH, FM_CAPTURE_CROP_HEIGHT, &crop))
        FM_capture_crop_exif_status = FM_capture_crop_write_exif_header(output, (unsigned int)size, &crop,
                                          capture.zoom_numerator < capture.zoom_denominator, 0) ? 2 : 3;
    return size;
}
/* JPEG-only uses image_relocate_jpeg_payload; RAW+JPEG also constructs its
 * JPEG header through image_build_raw_header. Cover both verified sites.
 * The completed RAF copy is marked CropFlag=1 by the later RAF hook. */
FM_HOOK_CALL(image_relocate_jpeg_payload, metadata_write_exif_header, 1, capture_crop_exif);
FM_HOOK_CALL(image_build_raw_header, metadata_write_exif_header, 1, capture_crop_exif);

/* This call runs after compression, before the output service consumes the
 * scatter list. header_00 is the JPEG EXIF buffer even when mode_f308 == 1:
 * RAW+JPEG shares this work record with the RAW output bookkeeping. The RAF
 * header and its completed preview copy use separate buffers. Validate the
 * JPEG header itself rather than using the RAW transport mode as a gate. */
static void capture_crop_output(struct stream_scatter_list *list, const struct image_work *image)
{
    struct FM_capture_crop capture;
    struct FM_crop_rectangle crop;
    if (FM_capture_crop_set_exif_output(image->header_00, image->header_size_08,
                                            image->primary_first_f4, image->primary_second_f8, 0, 0, 100)) {
        FM_capture_crop_scale_exif_focal(image->header_00, image->header_size_08, FM_capture_crop_digital_zoom());
        FM_capture_crop_current(&capture);
        if (FM_capture_crop_bounds(&capture, FM_CAPTURE_CROP_WIDTH, FM_CAPTURE_CROP_HEIGHT, &crop))
            FM_capture_crop_exif_status = FM_capture_crop_write_exif_header(
                image->header_00, image->header_size_08, &crop,
                capture.zoom_numerator < capture.zoom_denominator, 0) ? 2 : 3;
    }
    image_build_scatter_list(list, image);
}
/* Verified X70 1.10: 0x0116bbe8, stock word 0xeb2d88d5; X-E2S 1.11: 0x01195db0, 0xeb2d6053. */
FM_HOOK_CALL(record_apply_capture_dimensions, image_build_scatter_list, 1, capture_crop_output);
