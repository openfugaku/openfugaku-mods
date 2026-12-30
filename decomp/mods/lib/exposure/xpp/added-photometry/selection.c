/* HIGHLIGHT and optional RAW HIGHLIGHT share one photometry choice. lib/menu-stock-choices owns its
 * staged UI value, SETTINGS.JSN entry, commit checkpoint and rollback.
 */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "../../include/fm_exposure_added_photometry.h"
#include "FM_metering_xpp.h"
#include "xpp_settings.h"
#include "../../include/target/fm_added_photometry_xpp.h"

#ifndef XPP_PHOTOMETRY_RECIPE_KEYS
#define XPP_PHOTOMETRY_RECIPE_KEYS 0, 2, 1, 3
#endif
#define PHOTOMETRY_MULTI 0u
#define PHOTOMETRY_HIGHLIGHT HIGHLIGHT_XPP_MENU_KEY
#define CUSTOM_SETTING_RESTORE 0x5bu

static X70_SHARED volatile unsigned int highlight_enabled;
X70_SHARED volatile int highlight_xpp_status = -2;
/* RAW HIGHLIGHT: its mod is in the image, and it is offered now. */
static X70_SHARED volatile unsigned int raw_added, raw_offered;

int raw_highlight_xpp_available(void)
{
    return raw_offered && raw_highlight_xpp_quality();
}

static unsigned int remembered(void *context)
{
    (void)context;
    return highlight_enabled ? HIGHLIGHT_XPP_MENU_KEY + highlight_enabled - 1 : X70_MOD_VALUE_NONE;
}

static unsigned int current(void *context)
{
    unsigned int key = remembered(context);
    if (key == RAW_HIGHLIGHT_XPP_MENU_KEY && !raw_highlight_xpp_available())
        return HIGHLIGHT_XPP_MENU_KEY;
    return key;
}

static void changed(void)
{
    if (raw_added) raw_highlight_xpp_changed();
}

static void apply(void *context, unsigned int key)
{
    (void)context;
    if (key != PHOTOMETRY_HIGHLIGHT &&
        (key != RAW_HIGHLIGHT_XPP_MENU_KEY || !raw_added)) return;
    /* Hidden keys still restore through the stock-choice engine. Preserve RAW
     * as a logical preference while current() exposes its quality fallback. */
    x70_settings_apply_stock(XPP_SETP_PHOTOMETRY, PHOTOMETRY_MULTI);
    highlight_enabled = key - HIGHLIGHT_XPP_MENU_KEY + 1;
    changed();
}

static void clear(void *context, unsigned int key)
{
    (void)context;
    (void)key;
    highlight_enabled = 0;
    changed();
}

static const char *const highlight_names[] = { "highlight", "raw-highlight" };
X70_STOCK_CHOICE(highlight_choice, XPP_SETP_PHOTOMETRY, PHOTOMETRY_HIGHLIGHT,
                 "photometry", highlight_names,
                 .current = current, .remembered = remembered, .apply = apply, .clear = clear);

static int hidden(unsigned int key, unsigned int effective)
{
    (void)effective;
    return key == RAW_HIGHLIGHT_XPP_MENU_KEY && !raw_highlight_xpp_available();
}

void highlight_xpp_refresh(void)
{
    (void)xpp_menu_stock_relayout(XPP_SETP_PHOTOMETRY);
}

void FM_Exposure_offerHighlightPhotometry(bool offered)
{
    (void)offered;
    if (highlight_xpp_status != -2) return;
    highlight_xpp_status = highlight_choice_register();
    xpp_menu_stock_filter(XPP_SETP_PHOTOMETRY, hidden);
    if (!raw_added) xpp_menu_stock_show(XPP_SETP_PHOTOMETRY, 1);
}

void highlight_xpp_offer_raw(int offered)
{
    raw_offered = offered;
    if (raw_added) {
        changed();
        return;
    }
    raw_added = 1;
    if (highlight_xpp_status != -2) xpp_menu_stock_show(XPP_SETP_PHOTOMETRY, 2);
}

enum FM_AddedPhotometry FM_Exposure_requestedPhotometry(void)
{
    /* This callback runs on the live metering path. The stock setting getter may
     * write its own bank bookkeeping while resolving a value, so keep queue
     * identity on the choice latch. Stock row changes clear that latch through
     * the choice library before the native setting is applied. */
    if (!highlight_enabled) return FM_ADDED_PHOTOMETRY_NONE;
    return current(0) == RAW_HIGHLIGHT_XPP_MENU_KEY ? FM_ADDED_PHOTOMETRY_RAW : FM_ADDED_PHOTOMETRY_HIGHLIGHT;
}

/* The transport that carries the mark and the scene map starts with stock's
 * shooting screen. */
volatile int highlight_xpp_policy_status = -2;
static void start(void) { highlight_xpp_policy_status = FM_metering_xpp_record(1) ? 0 : -3; }
XPP_LATE_START(start);

int highlight_xpp_selected(void)
{
    return highlight_enabled != 0;
}

int highlight_xpp_raw_selected(void)
{
    return highlight_enabled == 2;
}

void highlight_xpp_custom_setting_restored(unsigned int operation, unsigned int setting)
{
    if (operation == CUSTOM_SETTING_RESTORE && setting == XPP_SETP_PHOTOMETRY) {
        highlight_enabled = 0;
        changed();
    }
}

#ifdef XPP_RECIPES_FILES
#include "fm_custom_setting.h"
#include "x70_stock_choices.h"

/* Recipe order is multi, spot, average, center weighted, highlight, RAW highlight. */
static const unsigned char FM_Photometry_stockKeys[] = { XPP_PHOTOMETRY_RECIPE_KEYS };
static int FM_Photometry_recipeCurrent(int *values)
{
    unsigned int i, key;
    if (highlight_enabled) {
        values[0] = 3 + (int)highlight_enabled;
        return 1;
    }
    key = x70_settings_current_stock(XPP_SETP_PHOTOMETRY);
    for (i = 0; i < sizeof FM_Photometry_stockKeys; ++i)
        if (key == FM_Photometry_stockKeys[i]) { values[0] = (int)i; return 1; }
    return 0;
}
static void FM_Photometry_recipeApply(const int *values, int persist)
{
    unsigned int value = (unsigned int)values[0];
    int before[1];
    if (FM_Photometry_recipeCurrent(before) && before[0] == values[0]) {
        if (persist) x70_stock_choice_changed(XPP_SETP_PHOTOMETRY);
        return;
    }
    if (value < sizeof FM_Photometry_stockKeys) {
        unsigned int key = FM_Photometry_stockKeys[value];
        x70_settings_apply_stock(XPP_SETP_PHOTOMETRY, key);
        clear(0, key);
    } else {
        if (value == 5 && !raw_added) return;
        apply(0, HIGHLIGHT_XPP_MENU_KEY + value - 4);
    }
    if (persist) x70_stock_choice_changed(XPP_SETP_PHOTOMETRY);
}
static const char *const FM_Photometry_recipeLabels[] = {
    "MULTI", "SPOT", "AVERAGE", "CENTER WEIGHTED", "HIGHLIGHT", "RAW HIGHLIGHT",
};
static const struct FM_CustomValue FM_Photometry_recipeValues[] = {
    {"PHOTOMETRY", "PHOTOMETRY", FM_Photometry_recipeLabels, 0},
};
FM_CUSTOM_SETTING(photometry) = {
    .values = FM_Photometry_recipeValues, .current = FM_Photometry_recipeCurrent,
    .apply = FM_Photometry_recipeApply,
};
#endif
