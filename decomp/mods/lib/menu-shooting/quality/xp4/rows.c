/* The added qualities in the X-Processor 4's IMAGE QUALITY lists, with the stock artwork of the quality each
 * stands on: these bodies have none drawn for them. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "xpp_quality_keys.h"
#include "target/fm_ultrafine_port.h"

XPP_MENU_TEXT(jpeg_max_ultra_text, "ULTRAFINE");
XPP_MENU_TEXT(jpeg_max_ultra_raw_text, "ULTRAFINE+RAW");
static const unsigned int likes[] = XPP_QUALITY_LIKES;
static const struct xpp_menu_stock_label labels[] = {
    { &jpeg_max_ultra_text, 0, 0, 0, 0 },
    { &jpeg_max_ultra_raw_text, 0, 0, 0, 0 },
};
XPP_MENU_STOCK_ROWS(jpeg_max_rows, image_quality, FM_ULTRAFINE_KEY, likes, labels);
