#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "media/metadata_raf.h"
#include "fm_capture_crop_target.h"
#include "fm_crop_jpeg.h"

/* The RAF builder copies the preview JPEG and then the RAF header records
 * where it starts. Patch that copy once the header knows its offset. */

#define RAF_PREVIEW_OFFSET 0x54
#define RAF_PREVIEW_SIZE 0x58

static unsigned int be32(const unsigned char *value)
{ return ((unsigned int)value[0] << 24) | ((unsigned int)value[1] << 16) |
         ((unsigned int)value[2] << 8) | value[3]; }

static void capture_crop_raf_preview(struct metadata_raf_job *job)
{
    unsigned char *output;
    unsigned int preview_offset, preview_size;
    struct FM_capture_crop capture;
    struct FM_crop_rectangle crop;
    metadata_build_raf_header(job);
    output = job->output_00;
    if (!output) return;
    preview_offset = be32(output + RAF_PREVIEW_OFFSET);
    preview_size = be32(output + RAF_PREVIEW_SIZE);
    if (preview_offset < 108 || !preview_size) return;
    FM_capture_crop_current(&capture);
    if (!FM_capture_crop_bounds(&capture, FM_CAPTURE_CROP_WIDTH, FM_CAPTURE_CROP_HEIGHT, &crop)) return;
    FM_capture_crop_write_jpeg(output + preview_offset, preview_size, &crop,
                               capture.zoom_numerator < capture.zoom_denominator, 1);
}

X70_TOOL_ENTRY(FM_capture_crop_write_jpeg);
FM_HOOK_BL((unsigned int)&record_initialize_capture_output_context + 0x50, capture_crop_raf_preview);
