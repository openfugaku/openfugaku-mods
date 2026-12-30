#include "../../include/fm_stock_framing_guide.h"
#include "xpp_menu_entries.h"

unsigned int ui_setting_current_value(unsigned int setting);

/* The profile keys: 0 GRID 9, 1 HD FRAMING, 3 GRID 24; key 2 has no row. */
enum FM_FramingGuide FM_StockFramingGuide_saved(void)
{
#ifdef XPP_FRAMING_XE3
    /* The menu enumerates the guide choices in mode 1, before stock can
     * read setting 0x128. Use its default only for that early query. */
    extern volatile unsigned char ui_mode;
    if (ui_mode == 1) return FM_GUIDE_GRID_9;
#endif
    const unsigned int key = ui_setting_current_value(XPP_OSD_FRAME_SETTING);
    return key == 3 ? FM_GUIDE_GRID_24 : key == 1 ? FM_GUIDE_HD_FRAMING : FM_GUIDE_GRID_9;
}
