/* Shared I.Q. IMAGE SIZE descriptor 0x00ee2374 on both X-E3 1.32
 * selectors. Its native rows have keys 1,2,3; 5,6,7; 9,10,11. The
 * low two bits select the aspect, the high bits select L/M/S. The row is
 * read and applied past the menu engine's own hooks. */
#include "../../include/fm_stock_picture_aspect.h"
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_picture_aspect.h"
#include "target/fm_picture_aspect_provider.h"

enum { IMAGE_SIZE = 0x1fe, REC = 3, SETUP_REC = 5, MOVIE = 0x2c };

extern const volatile unsigned char input_aspect[], input_settings[];
extern volatile unsigned char ui_mode;
void setp_effective_get_hook_stock(void);
void setp_apply_row_hook_stock(void);

bool FM_StockPictureAspect_offered(void) { return true; }

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    const struct FM_PictureAspect aspect = {width, height};
    const unsigned int mode = ui_mode;
    if ((mode != REC && mode != SETUP_REC) || input_settings[0] == MOVIE) return FM_StockAspectHolder_NONE;
    if (FM_PictureAspect_native(aspect) != FM_CAMERA_ASPECT_3_2) return FM_StockAspectHolder_CAMERA;
    return FM_PictureAspect_equal(aspect, 3, 2) || FM_PictureShape_cropsAspect() ?
        FM_StockAspectHolder_SELECTION : FM_StockAspectHolder_NONE;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    const unsigned int native = FM_PictureAspect_native((struct FM_PictureAspect){width, height});
    const unsigned int key = FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, unsigned int (unsigned int))(IMAGE_SIZE);
    unsigned int wanted;
    if (key >= 12 || !(key % 4)) return false;
    wanted = key - key % 4 + native;
    if (wanted != key) {
        FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, unsigned int (unsigned int, unsigned int))(IMAGE_SIZE, wanted);
        if (input_aspect[0] != native) return false;
    }
    return true;
}
