/* DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE on X-Processor Pro (fm_stock_tone_range.h),
 * here because every part of it is lib/menu's. Stock calls go through lib/menu's hook bodies (stock code past every hook):
 * the current row key is setp_effective_get's, a choice is applied with
 * setp_apply_row, and the softest tone key is conv_lookup's, as on EXR II
 * (uicom_map_setting_code). The stock setter controls DR availability. */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_layout.h"
#include "fm_stock_tone_range.h"

/* The I.Q. list's stock rows, shown disabled while the settings are held. */
#ifndef XPP_TONE_ROW_DRANGE
#define XPP_TONE_ROW_DRANGE 0x19
#endif
#ifndef XPP_TONE_CURVE_ROW_HIGHLIGHT
#define XPP_TONE_CURVE_ROW_HIGHLIGHT 0x1d
#endif
#ifndef XPP_TONE_CURVE_ROW_SHADOW
#define XPP_TONE_CURVE_ROW_SHADOW 0x1e
#endif
#ifndef XPP_D_RANGE_PRIORITY_TONE_KEY_MAX
#define XPP_D_RANGE_PRIORITY_TONE_KEY_MAX 4
#endif

void setp_apply_row_hook_stock(void);
void setp_effective_get_hook_stock(void);
void conv_lookup_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);
typedef unsigned int setp_effective_get_fn(unsigned int);
typedef unsigned int conv_lookup_fn(unsigned int, unsigned int, unsigned int, unsigned int);

static const unsigned int stock[FM_STOCK_TONE_RANGE_COUNT] = {
    [FM_STOCK_TONE_RANGE_DYNAMIC_RANGE] = XPP_SETP_DRANGE,
    [FM_STOCK_TONE_RANGE_HIGHLIGHT] = XPP_SETP_HIGHLIGHT,
    [FM_STOCK_TONE_RANGE_SHADOW] = XPP_SETP_SHADOW,
};

static int (*is_held)(void);

int FM_StockToneRange_read(enum FM_StockToneRange setting)
{
    return (int)FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, setp_effective_get_fn)(stock[setting]);
}

void FM_StockToneRange_apply(enum FM_StockToneRange setting, int key)
{
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(stock[setting], (unsigned int)key);
}

/* Stock's own state for a row of the setting's list: 0 selectable, 2 disabled, 3 hidden.
 * DR200 and DR400 are disabled below ISO 400 and ISO 800. */
extern unsigned int menucom_request(unsigned int property, unsigned int value) __attribute__((long_call));
bool FM_StockToneRange_available(enum FM_StockToneRange setting, int key)
{
    return (menucom_request(stock[setting], (unsigned int)key) & 0xffu) < 2u;
}

int FM_StockToneRange_softestTone(void)
{
    /* XPP stock tone code 4 is neutral on the X-T20 and X-E3. */
    return (int)FM_ENTRY_ARGS_STOCK(conv_lookup_hook, conv_lookup_fn)(XPP_SETP_HIGHLIGHT, 4, 3, 0);
}

int FM_StockToneRange_lastTone(void) { return XPP_D_RANGE_PRIORITY_TONE_KEY_MAX; }

enum FM_StockToneRange FM_StockToneRange_named(unsigned int stock_setting)
{
    unsigned int i;
    for (i = 0; i < FM_STOCK_TONE_RANGE_COUNT; ++i)
        if (stock[i] == stock_setting) break;
    return (enum FM_StockToneRange)i;
}

static int grey(unsigned int property, unsigned int value)
{
    return property == XPP_MENUCOM_PROPERTY &&
        (value == XPP_TONE_ROW_DRANGE || value == XPP_TONE_CURVE_ROW_HIGHLIGHT ||
         value == XPP_TONE_CURVE_ROW_SHADOW) && is_held && is_held();
}
XPP_MENU_ROW_RULE(d_range_priority_rows, grey, 0);

/* Stock here changes none of the three behind another setting's back, so
 * `moved` is never called; a held row has no artwork of its own. */
bool FM_StockToneRange_start(int (*held)(void), void (*moved)(void), bool open_row)
{
    (void)moved; (void)open_row;
    is_held = held;
    return true;
}

void FM_StockToneRange_setReason(uint32_t artwork) { (void)artwork; }
uint32_t FM_StockToneRange_rowArtwork(void) { return 0; }
void FM_StockToneRange_commit(void (*change)(void)) { change(); }
int FM_StockToneRange_post(void (*work)(void)) { return x70_menu_post(work); }
