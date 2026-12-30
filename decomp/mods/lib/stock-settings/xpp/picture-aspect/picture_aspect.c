/* UI_SETP_PIXEL uses four keys per size: a size's row and the still aspect in one. The aspect is
 * set by applying the row of the live size at the wanted aspect. */
#include "../../include/fm_stock_picture_aspect.h"
#include "x70mod.h"
#include "target/fm_picture_aspect_provider.h"

extern unsigned int ui_setting_current_value(unsigned int property);
extern void image_size_apply_row(unsigned int property, unsigned int key);
extern volatile unsigned char ui_mode, movie_drive;

/* The live row's key while a still aspect can be set, or 0, which is no row. */
static unsigned int live_key(void)
{
    const unsigned int mode = ui_mode;
    unsigned int key;
    if (mode != XPP_UI_MODE_REC && mode != XPP_UI_MODE_SETUP_REC) return 0;
    key = ui_setting_current_value(XPP_SETP_PIXEL);
    return key < XPP_IMAGE_SIZE_ASPECT_STRIDE * XPP_IMAGE_SIZE_STOCK_SIZES ? key : 0;
}

bool FM_StockPictureAspect_offered(void) { return movie_drive != XPP_IMAGE_SIZE_MOVIE_DRIVE; }

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    if (!FM_StockPictureAspect_offered() || !live_key()) return FM_StockAspectHolder_NONE;
    return FM_PictureAspect_native((struct FM_PictureAspect){width, height}) == FM_CAMERA_ASPECT_3_2 ?
        FM_StockAspectHolder_SELECTION : FM_StockAspectHolder_CAMERA;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    const unsigned int key = live_key();
    const unsigned int wanted = key - key % XPP_IMAGE_SIZE_ASPECT_STRIDE +
        FM_PictureAspect_native((struct FM_PictureAspect){width, height});
    if (!key) return false;
    if (key != wanted) image_size_apply_row(XPP_SETP_PIXEL, wanted);
    return true;
}
