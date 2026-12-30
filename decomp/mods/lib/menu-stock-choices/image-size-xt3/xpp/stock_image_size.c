/* UI_SETP_PIXEL uses four keys per size. The three native UI tables use
 * presentation keys outside that range, translated before stock sees them. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_icons.h"
#include "xpp_menu_stock.h"
#include "stock_image_size.h"

extern unsigned int ui_setting_current_value(unsigned int property);
extern void image_size_apply_row(unsigned int property, unsigned int key);
extern volatile unsigned char ui_mode;
extern const volatile unsigned int menu_node[];
extern char recmenu_pixel_table[], mymenu_pixel_table[];

unsigned int FM_XppImageSize_stockKey(void)
{
    return ui_setting_current_value(FM_XppImageSize_property);
}

static int shown(unsigned int *key)
{
    unsigned int stock = FM_XppImageSize_stockKey();
    if (stock >= XPP_IMAGE_SIZE_ASPECT_STRIDE * XPP_IMAGE_SIZE_STOCK_SIZES) return 0;
    *key = XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY + stock / XPP_IMAGE_SIZE_ASPECT_STRIDE;
    return 1;
}

static void native_key(unsigned int *key)
{
    unsigned int size = *key - XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY;
    if (size < XPP_IMAGE_SIZE_STOCK_SIZES) {
        unsigned int stock = FM_XppImageSize_stockKey();
        *key = XPP_IMAGE_SIZE_ASPECT_STRIDE * size + (stock < XPP_IMAGE_SIZE_STOCK_SIZES * XPP_IMAGE_SIZE_ASPECT_STRIDE ? stock % XPP_IMAGE_SIZE_ASPECT_STRIDE : 1);
    }
}

const struct xpp_menu_stock_projection xpp_menu_stock_projection = {
    FM_XppImageSize_property, shown, native_key,
};

/* The stock nine-choice popup draws counts for all size/aspect combinations.
 * Use the normal three-row popup and its ordinary stock selection bar. */
int image_size_popup_counts_hook(unsigned int *args)
{
    unsigned int mode = ui_mode, table = menu_node[0];
    if ((mode != XPP_UI_MODE_REC && mode != XPP_UI_MODE_SETUP_REC) ||
        (table != (unsigned int)recmenu_pixel_table && table != (unsigned int)mymenu_pixel_table)) return 0;
    args[0] = 0;
    return 1;
}
FM_HOOK_ENTRY_ARGS(image_size_popup_counts, image_size_popup_counts_hook);

#define SIZES(X) X(l, 0) X(m, 1) X(s, 2)
#define ROW(size, index) {XPP_IMAGE_SIZE_FIRST_PROJECTION_KEY + index, 0},
const struct xpp_stock_row FM_XppImageSize_rows[] = {
    SIZES(ROW) {XPP_STOCK_ROW_END, 0},
};
#undef ROW
_Static_assert(sizeof FM_XppImageSize_rows / sizeof FM_XppImageSize_rows[0] ==
               XPP_IMAGE_SIZE_STOCK_SIZES + 1, "stock IMAGE SIZE rows and projected artwork must agree");

#define SIZE_ART(size, index) \
    extern const unsigned char size_##size##_fn_gvff[], size_##size##_iq_gvff[], \
        size_##size##_iq_popup_gvff[], size_##size##_quick_gvff[], \
        size_##size##_badge_gvff[]; \
    XPP_ICON(FM_XppImageSize_##size##_fn, 72, 36, size_##size##_fn_gvff); \
    XPP_ICON(FM_XppImageSize_##size##_iq, 150, 42, size_##size##_iq_gvff); \
    XPP_ICON(FM_XppImageSize_##size##_iq_popup, 320, 42, size_##size##_iq_popup_gvff); \
    XPP_ICON(FM_XppImageSize_##size##_quick, 80, 48, size_##size##_quick_gvff); \
    XPP_ICON(FM_XppImageSize_##size##_badge, 48, 42, size_##size##_badge_gvff);
SIZES(SIZE_ART)
#undef SIZE_ART

#define ICON(size, view) XPP_ICON_WORD(FM_XppImageSize_##size##_##view)
#define IQ_RECORD(size, index) {{[1] = ICON(size, iq), [2] = ICON(size, iq_popup)}},
#define FN_RECORD(size, index) {{[0] = XPP_IMAGE_SIZE_FN_TITLE, [2] = ICON(size, fn), [4] = ICON(size, fn)}},
#ifdef XPP_IMAGE_SIZE_Q_TITLE
#if XPP_IMAGE_SIZE_Q_ICON_WORD == 0
#error "IMAGE SIZE Q title and icon require distinct words"
#endif
#define Q_TITLE [0] = XPP_IMAGE_SIZE_Q_TITLE,
#else
#define Q_TITLE
#endif
#define Q_RECORD(size, index) {{Q_TITLE [XPP_IMAGE_SIZE_Q_ICON_WORD] = ICON(size, quick)}},
const struct xpp_stock_record FM_XppImageSize_iq[] = {SIZES(IQ_RECORD)};
const struct xpp_stock_record FM_XppImageSize_fn[] = {SIZES(FN_RECORD)};
const struct xpp_stock_record FM_XppImageSize_quick[] = {SIZES(Q_RECORD)};
#undef Q_RECORD
#undef Q_TITLE
#undef FN_RECORD
#undef IQ_RECORD
#undef ICON
#undef SIZES

#define SIZE_TABLE(table, resources) \
    extern char table##_table[], table##_rows[], table##_resources[]; \
    FM_HOOK_WORD((unsigned int)table##_table + XPP_MENU_ROWS_OFFSET, \
                  FM_XppImageSize_rows, table##_rows, FM_PHASE_STARTUP); \
    FM_HOOK_WORD((unsigned int)table##_table + XPP_MENU_RESOURCES_OFFSET, \
                  resources, table##_resources, FM_PHASE_STARTUP)
SIZE_TABLE(recmenu_pixel, FM_XppImageSize_iq);
SIZE_TABLE(mymenu_pixel, FM_XppImageSize_iq);
SIZE_TABLE(fn_pixel, FM_XppImageSize_fn);
SIZE_TABLE(quickmenu_pixel, FM_XppImageSize_quick);
#undef SIZE_TABLE
