/* UI_SETP_SUPER_RESOLUTION_ZOOM_STEP on the X100F 2.12: OFF, x1.4, x2.0. A choice is applied
 * through the stock setting, as stock's own menu commit; stock answers NOT_ALLOWED where it
 * disallows the teleconverter. */
#include "../../include/fm_stock_focal_length.h"

enum { SETP_ZOOM_STEP = 0x15, NOT_ALLOWED = 0x7ffffffe };
unsigned int ui_setting_current_value(unsigned int setting);
void ui_apply_setting(unsigned int setting, unsigned int value_code);

/* The native menu enumerates actions before the stock getter's code is mapped.
 * On X100F 2.12 the first enumeration is in mode 1, where the continuation at
 * 0x14c47b4 takes a prefetch abort. The shooting menu itself runs in REC. */
extern volatile unsigned char ui_mode;

static unsigned int zoom_step(void)
{
    enum { REC = 3 };
    return ui_mode == REC ? ui_setting_current_value(SETP_ZOOM_STEP) : NOT_ALLOWED;
}

int FM_StockFocalLength_saved(void)
{
    unsigned int step = zoom_step();
    return step < FM_STOCK_FOCAL_LENGTH_STEPS ? (int)step : -1;
}

int FM_StockFocalLength_applied(void) { return FM_StockFocalLength_saved(); }

bool FM_StockFocalLength_available(void)
{
    return zoom_step() != NOT_ALLOWED;
}

bool FM_StockFocalLength_allows(unsigned int step)
{
    return step < FM_STOCK_FOCAL_LENGTH_STEPS && FM_StockFocalLength_available();
}

enum FM_SettingSyncResult FM_StockFocalLength_apply(unsigned int step)
{
    if (!FM_StockFocalLength_allows(step)) return FM_SETTING_SYNC_FAILED;
    ui_apply_setting(SETP_ZOOM_STEP, step);
    return FM_SETTING_SYNC_COMMITTED;
}
