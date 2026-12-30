/* The levels below -4 of development/xp4/noise-floor in stock's NOISE REDUCTION
 * lists, and the choice: stock holds -4 underneath. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "fm_custom_extra.h"
#include "target/fm_noise_floor_port.h"
#include "noise_body.h"

#define NR NOISE_BODY_PROPERTY  /* NOISE REDUCTION (stills) */
#define LIKE 0u                 /* stored 0 = -4 */
#define FIRST ((unsigned int)FM_NOISE_XP4_LUMA_OFF)
#define COUNT 2u

X70_SHARED volatile unsigned int nr_xp4_enabled, nr_xp4_value;
X70_SHARED volatile int nr_xp4_status = -2;         /* enrollment result; -2 before FM_BootSettings */

XPP_MENU_TEXT(nr_xp4_luma_off_text, "LUMA NR OFF");
XPP_MENU_TEXT(nr_xp4_color_low_text, "COLOR NR LOW");
static const unsigned int likes[] = { LIKE, LIKE };
static const struct xpp_menu_stock_label labels[] = {
    { &nr_xp4_luma_off_text, 0, 0, 0, 0 },
    { &nr_xp4_color_low_text, 0, 0, 0, 0 },
};
XPP_MENU_STOCK_ROWS(nr_xp4_rows, noise_reduction, FM_NOISE_XP4_LUMA_OFF, likes, labels);

/* The levels are withdrawn; nothing is enrolled unless they were offered. */
X70_SHARED static volatile unsigned int withdrawn;
int FM_NoiseFloor_hidden(void) { return withdrawn != 0; }

static int extra(unsigned int key) { return key >= FIRST && key < FIRST + COUNT; }

/* The extra key only while the stock value underneath is -4: a recalled C1-C7 profile, an
 * SD-card-less boot or a stock choice wins. */
static unsigned int remembered(void *unused)
{
    (void)unused;
    if (!nr_xp4_enabled || !extra(nr_xp4_value) || x70_settings_current_stock(NR) != LIKE)
        return X70_MOD_VALUE_NONE;
    return nr_xp4_value;
}

static unsigned int current(void *unused)
{
    return withdrawn ? X70_MOD_VALUE_NONE : remembered(unused);
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (!extra(key)) return;
    x70_settings_apply_stock(NR, LIKE);
    nr_xp4_enabled = 1;
    nr_xp4_value = key;
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    nr_xp4_enabled = 0;
    nr_xp4_value = key;
}

static const char *const nr_names[] = { "luma_off", "color_low" };
X70_STOCK_CHOICE(nr_xp4_choice, NR, FIRST, "noise_reduction", nr_names,
    .current = current, .remembered = remembered, .apply = apply, .clear = clear);

static int hidden(unsigned int key, unsigned int effective)
{
    (void)effective;
    return withdrawn && extra(key);
}

unsigned int FM_NoiseRows_current(void) { return current(0); }

void FM_NoiseRows_offer(int offered)
{
    withdrawn = !offered;
    if (nr_xp4_status != -2) {
        (void)xpp_menu_stock_relayout(NR);
        return;
    }
    nr_xp4_status = nr_xp4_choice_register();
    xpp_menu_stock_filter(NR, hidden);
}

/* C1-C7 carry the extra key (lib/custom-setting-extras): the slot's own stock level is its NR
 * level, so 0 means no extra row, and an extra key stands on -4 as above. Recall restores the
 * stock level first and then this value, so a slot whose level is not -4 ends with no extra. */
static int nr_extra_get(void)
{
    unsigned int key = remembered(0);
    return key == X70_MOD_VALUE_NONE ? 0 : (int)key;
}

static void nr_extra_set(int value)
{
    if (!extra((unsigned int)value)) {
        nr_xp4_enabled = 0;
        return;
    }
    apply(0, (unsigned int)value);
}

static const struct FM_CustomExtra nr_extra = {"noise_reduction_extra", 0, nr_extra_get, nr_extra_set, NR};
FM_CUSTOM_EXTRA_ENROLL(nr_extra);
