/* The added qualities of encoder/xpp/ultrafine-choice in stock's IMAGE QUALITY lists. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "xpp_quality_keys.h"
#include "xpp_stock_feel_icons.h"
#include "target/fm_ultrafine_port.h"

XPP_MENU_TEXT(jpeg_max_ultra_text, "ULTRAFINE");
XPP_MENU_TEXT(jpeg_max_ultra_raw_text, "ULTRAFINE+RAW");
static const unsigned int likes[] = XPP_QUALITY_LIKES;
static const struct xpp_menu_stock_label labels[] = {
    { &jpeg_max_ultra_text, 0, FM_STOCK_ICON(ultrafine_fn), FM_STOCK_ICON(ultrafine_q), 0 },
    { &jpeg_max_ultra_raw_text, 0, FM_STOCK_ICON(ultrafine_raw_fn), FM_STOCK_ICON(ultrafine_raw_q), 0 },
};
XPP_MENU_STOCK_ROWS(jpeg_max_rows, image_quality, FM_ULTRAFINE_KEY, likes, labels);
