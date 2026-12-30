/* The levels below -4 of development/xpp/noise-floor. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "target/fm_noise_floor_port.h"

#define LIKE 0u /* stored 0 = -4 */

XPP_MENU_TEXT(nr_low_text, "NR LOW");
XPP_MENU_TEXT(nr_off_text, "NR OFF");
static const unsigned int likes[] = { LIKE, LIKE };
static const struct xpp_menu_stock_label labels[] = {
    { .text = &nr_low_text },
    { .text = &nr_off_text },
};
XPP_MENU_STOCK_ROWS(nr_xt20_rows, noise_reduction, FM_NOISE_XPP_MINUS_5, likes, labels);
