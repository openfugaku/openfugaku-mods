/* The photo shown after a shot, clipped by the display controller. The masks
 * (../framing-callers/review.c, review_continuous.c) are OSD and are published up to
 * 300 ms after the photo, so on their own they let the whole 3:2 field show
 * first. Stock sets the image's clip in the same submission that shows it: the
 * timed reviews on the primary plane, CONTINUOUS and its transitions on the
 * overlay plane, and both again when the review moves between the LCD and the
 * viewfinder. These four routines show nothing but that photo. */
#include "../../include/fm_stock_display_framing.h"
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"
#include "ui/record/ui_input_settings.h"

#define PANORAMA 0x1d /* ui_name_mode_record */

/* The picture's part of the 3:2 field centered in the rectangle stock clips to:
 * the whole LCD, the viewfinder's field, or the whole viewfinder panel. */
static int photo_clip(const unsigned short *stock, unsigned short *clip)
{
    const struct FM_StockDisplayFraming framing = FM_StockDisplay_framing(false);
    const unsigned int width = framing.photo_width, height = framing.photo_height;
    unsigned int field_width = stock[2], field_height = stock[3], w, h;
    /* A desqueezed review keeps the mask alone. */
    if (!FM_Exr2Framing_crops(&framing) || framing.stretch > 100 ||
        ui_input_settings.record_mode == PANORAMA || !width || !height)
        return 0;
    /* The viewfinder's field is 1024x682, a third of a row short of 3:2. */
    if (field_height * 3 > field_width * 2) field_height = field_width * 2 / 3;
    else if (field_height * 3 + 3 < field_width * 2) field_width = field_height * 3 / 2;
    /* Photo sides are below 2^13 and display sides below 2^12. */
    if (width * field_height >= height * field_width) {
        w = field_width; h = (height * field_width + width / 2) / width;
    } else {
        h = field_height; w = (width * field_height + height / 2) / height;
    }
    if (!w || !h) return 0;
    clip[0] = (unsigned short)(stock[0] + (stock[2] - w) / 2);
    clip[1] = (unsigned short)(stock[1] + (stock[3] - h) / 2);
    clip[2] = (unsigned short)w;
    clip[3] = (unsigned short)h;
    return 1;
}

void FM_Exr2Framing_reviewClip(int channel, const unsigned short *stock)
{
    unsigned short clip[4];
    display_write_selected_quad(channel, photo_clip(stock, clip) ? clip : stock);
}
FM_HOOK_CALL(record_display_buffer_path_A, display_write_selected_quad, 1, FM_Exr2Framing_reviewClip);
FM_HOOK_CALL(record_display_buffer_path_B, display_write_selected_quad, 1, FM_Exr2Framing_reviewClip);
FM_HOOK_CALL(record_display_buffer_path_B, display_write_selected_quad, 2, FM_Exr2Framing_reviewClip);
FM_HOOK_CALL(record_submit_saved_display_buffer, display_write_selected_quad, 1, FM_Exr2Framing_reviewClip);
FM_HOOK_CALL(record_apply_display_buffer_transition, display_write_selected_quad, 1, FM_Exr2Framing_reviewClip);
