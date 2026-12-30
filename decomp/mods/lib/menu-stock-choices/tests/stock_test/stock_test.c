/* Test mod for lib/menu-stock-choices (../../README.md): jpeg-max's IMAGE QUALITY choice
 * (keys 6 ULTRAFINE and 7 ULTRAFINE+RAW standing on FINE 0 and FINE+RAW 2) without its
 * capture side. current() shows an extra key only while the stock value underneath is its
 * like key, as jpeg-max's does.
 *
 * Rows shown at run time (xpp_menu_stock_show): a graph test writes 1 + a count to
 * stock_test_show_request; the next UI event in REC (the input observer) shows that many
 * extra rows and stores the call's result in stock_test_show_result. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "x70_menu.h"

#define QUALITY 0x1cau      /* UI_SETP_QUALITY */
#define ULTRA 6u
#define ULTRA_RAW 7u
#define MODE_REC 3u

extern volatile unsigned char ui_mode;

X70_SHARED volatile unsigned int stock_test_enabled, stock_test_value;
X70_SHARED volatile int stock_test_status = -2;     /* enrollment result; -2 before FM_BootSettings */
/* Calls of apply, clear and current. */
X70_SHARED volatile unsigned int stock_test_calls[3];
X70_SHARED volatile unsigned int stock_test_show_request, stock_test_shows;
X70_SHARED volatile int stock_test_show_result = 1;     /* 1 before the first call */

static unsigned int like(unsigned int key)
{
    return key == ULTRA ? 0 : 2;
}

static unsigned int current(void *unused)
{
    (void)unused;
    ++stock_test_calls[2];
    if (!stock_test_enabled || (stock_test_value != ULTRA && stock_test_value != ULTRA_RAW) ||
        x70_settings_current_stock(QUALITY) != like(stock_test_value))
        return X70_MOD_VALUE_NONE;
    return stock_test_value;
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    ++stock_test_calls[0];
    if (key != ULTRA && key != ULTRA_RAW) return;
    x70_settings_apply_stock(QUALITY, like(key));
    stock_test_enabled = 1;
    stock_test_value = key;
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    ++stock_test_calls[1];
    stock_test_enabled = 0;
    stock_test_value = key;
}

XPP_MENU_TEXT(stock_test_ultra_text, "ULTRAFINE");
XPP_MENU_TEXT(stock_test_ultra_raw_text, "ULTRAFINE+RAW");
static const unsigned int likes[] = { 0, 2 };
static const struct xpp_menu_stock_label labels[] = {
    { &stock_test_ultra_text, 0, 0 },
    { &stock_test_ultra_raw_text, 0, 0 },
};
XPP_MENU_STOCK_ROWS(stock_test_rows, image_quality, ULTRA, likes, labels);

static const char *const quality_names[] = { "ultra_fine", "ultra_fine_raw" };
X70_STOCK_CHOICE(stock_test_choice, QUALITY, ULTRA, "image_quality", quality_names,
    .current = current, .apply = apply, .clear = clear);

static void observe(unsigned int code, unsigned int argument, unsigned int phase)
{
    unsigned int request = stock_test_show_request;
    (void)code, (void)argument, (void)phase;
    if (!request || ui_mode != MODE_REC) return;
    stock_test_show_request = 0;
    stock_test_show_result = xpp_menu_stock_show(QUALITY, request - 1);
    ++stock_test_shows;
}

static void init(void)
{
    stock_test_status = stock_test_choice_register();
    x70_menu_input_observer = observe;
}
FM_ON(FM_BootSettings, init);
