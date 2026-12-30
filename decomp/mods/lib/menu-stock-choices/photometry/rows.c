/* HIGHLIGHT and RAW HIGHLIGHT in stock's PHOTOMETRY selectors (exposure/xpp/added-photometry
 * holds the choice). Stock choices and availability continue through the stock-choice engine. */
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "xpp_icons.h"
#include "fm_exposure_added_photometry.h"
#include "target/fm_added_photometry_xpp.h"

XPP_MENU_TEXT(highlight_xpp_text,"HIGHLIGHT");
XPP_MENU_TEXT(raw_highlight_xpp_text,"RAW HIGHLIGHT");
extern const unsigned char highlight_xpp_q_gvff[], highlight_xpp_fn_gvff[];
extern const unsigned char highlight_xpp_badge_gvff[], highlight_xpp_status_gvff[];
XPP_ICON(highlight_xpp_q_icon,80,48,highlight_xpp_q_gvff);
XPP_ICON(highlight_xpp_fn_icon,36,36,highlight_xpp_fn_gvff);
XPP_ICON(highlight_xpp_badge_icon,150,42,highlight_xpp_badge_gvff);
XPP_ICON(highlight_xpp_status_icon,60,30,highlight_xpp_status_gvff);

extern const unsigned char raw_highlight_xpp_q_gvff[], raw_highlight_xpp_fn_gvff[];
extern const unsigned char raw_highlight_xpp_badge_gvff[], raw_highlight_xpp_status_gvff[];
XPP_ICON(raw_highlight_xpp_q_icon,80,48,raw_highlight_xpp_q_gvff);
XPP_ICON(raw_highlight_xpp_fn_icon,36,36,raw_highlight_xpp_fn_gvff);
XPP_ICON(raw_highlight_xpp_badge_icon,150,42,raw_highlight_xpp_badge_gvff);
XPP_ICON(raw_highlight_xpp_status_icon,60,30,raw_highlight_xpp_status_gvff);

#ifdef XPP_HIGHLIGHT_REC_LCD_MULTI_ICON
extern const unsigned char highlight_xpp_standard_status_gvff[], raw_highlight_xpp_standard_status_gvff[];
XPP_ICON(highlight_xpp_standard_status_icon,36,30,highlight_xpp_standard_status_gvff);
XPP_ICON(raw_highlight_xpp_standard_status_icon,36,30,raw_highlight_xpp_standard_status_gvff);
static XPP_MENU_ICON_TEXT(highlight_xpp_menu_text, "HIGHLIGHT", XPP_ICON_WORD(highlight_xpp_standard_status_icon));
static XPP_MENU_ICON_TEXT(raw_highlight_xpp_menu_text, "RAW HIGHLIGHT", XPP_ICON_WORD(raw_highlight_xpp_standard_status_icon));
#endif

/* Match the native MULTI packet for each REC presentation. */
unsigned int xpp_menu_stock_rec_icon(unsigned int stock_resource,
                                    unsigned int width, unsigned int height)
{
    unsigned int highlight, raw;
    if (XPP_HIGHLIGHT_INFO_MULTI_ICON &&
        stock_resource == XPP_HIGHLIGHT_INFO_MULTI_ICON && width == 60 && height == 30) {
        highlight = XPP_ICON_WORD(highlight_xpp_status_icon);
        raw = XPP_ICON_WORD(raw_highlight_xpp_status_icon);
    }
#ifdef XPP_HIGHLIGHT_REC_LCD_MULTI_ICON
    else if (stock_resource == XPP_HIGHLIGHT_REC_LCD_MULTI_ICON && width == 30 && height == 25) {
        highlight = XPP_ICON_WORD(highlight_xpp_standard_status_icon);
        raw = XPP_ICON_WORD(raw_highlight_xpp_standard_status_icon);
    }
#endif
    else {
        return 0;
    }
    switch (FM_Exposure_requestedPhotometry()) {
    case FM_ADDED_PHOTOMETRY_RAW: return raw;
    case FM_ADDED_PHOTOMETRY_HIGHLIGHT: return highlight;
    default: return 0;
    }
}
static const unsigned int likes[]={0,0};
static const struct xpp_menu_stock_label labels[]={
    {
#ifdef XPP_HIGHLIGHT_REC_LCD_MULTI_ICON
      .text=&highlight_xpp_menu_text.label,
      .plain_text=&highlight_xpp_text,
#else
      .text=&highlight_xpp_text,
#endif
      .icon=XPP_ICON_WORD(highlight_xpp_fn_icon),
      .tile=XPP_ICON_WORD(highlight_xpp_q_icon),
      .badge=XPP_ICON_WORD(highlight_xpp_badge_icon) },
    {
#ifdef XPP_HIGHLIGHT_REC_LCD_MULTI_ICON
      .text=&raw_highlight_xpp_menu_text.label,
      .plain_text=&raw_highlight_xpp_text,
#else
      .text=&raw_highlight_xpp_text,
#endif
      .icon=XPP_ICON_WORD(raw_highlight_xpp_fn_icon),
      .tile=XPP_ICON_WORD(raw_highlight_xpp_q_icon),
      .badge=XPP_ICON_WORD(raw_highlight_xpp_badge_icon) }
};
XPP_MENU_STOCK_ROWS(highlight_xpp_rows,photometry,HIGHLIGHT_XPP_MENU_KEY,likes,labels);
