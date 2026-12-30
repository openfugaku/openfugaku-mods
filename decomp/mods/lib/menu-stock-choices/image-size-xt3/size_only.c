/* IMAGE SIZE's lists on the X-Processor 4 while the aspect is chosen apart from the size: the
 * 3:2 rows L, M and S and the 1.25x size's, which stock's readers always show (stock-settings
 * xp4/picture-aspect). The 16:9 and 1:1 rows are hidden. The 1.25x row is shown only while stock's
 * availability request shows it: stock answers MENUCOM_HIDDEN for it while SPORTS FINDER MODE is
 * off (X-T3 menucom_request(0x2d5, 12) = 3 in the emulator, 0 once SPORTS FINDER MODE is on), and
 * its apply of the row then does not take (the size reads back L). */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_xp4_image_size.h"
#include "xpp_menu_stock.h"

/* Target symbol: stock's availability request for one row of a setting. */
extern int menucom_request(unsigned int property, unsigned int key);

enum {
    IMAGE_SIZE_PROPERTY = XP4_IMAGE_SIZE_PROPERTY, NATIVE_3_2 = 1, MENUCOM_HIDDEN = 3,
    KEY_L = XP4_IMAGE_SIZE_KEY(0u, NATIVE_3_2), KEY_M = XP4_IMAGE_SIZE_KEY(1u, NATIVE_3_2),
    KEY_S = XP4_IMAGE_SIZE_KEY(2u, NATIVE_3_2), KEY_SPORTS_3_2 = XP4_IMAGE_SIZE_KEY(3u, NATIVE_3_2)
};

static int hidden(unsigned int key, unsigned int current)
{
    return key != current && ((key != KEY_L && key != KEY_M && key != KEY_S && key != KEY_SPORTS_3_2) ||
        (key == KEY_SPORTS_3_2 && menucom_request(IMAGE_SIZE_PROPERTY, key) == MENUCOM_HIDDEN));
}

XPP_MENU_STOCK_FILTER_ONLY(image_size_rows, image_size, hidden);

/* Held as a run-time filter too: stock's answers change with SPORTS FINDER MODE, which moves the
 * shown size (to the 1.25x size and back), and the library lays a filtered list out again when its
 * shown key moves (at stock's checkpoint, and when Focalized UI's picker opens). */
static void filter_image_size(void) { (void)xpp_menu_stock_filter(IMAGE_SIZE_PROPERTY, hidden); }
FM_ON(FM_BootSettings, filter_image_size);
