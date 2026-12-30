/* tone-steps on the X-T3 5.11 (README.md): HIGHLIGHT TONE and SHADOW TONE in half steps
 * (+3.5, +2.5, +1.5, +0.5, -0.5, -1.5 between the stock whole steps +4..-2).
 *
 * Menu: two X70_STOCK_CHOICEs through lib/menu-stock-choices and its tone-xt3 binding (I.Q.,
 * MY MENU, the Q list and the custom-setting editor). Stock keys are 0..6 (+4..-2, the row's
 * value in tenths is column 3 of the setting's conversion table: 40..-20); the extra keys 10..15
 * each stand on the stock key next to them toward zero (+1.5 on +1, -0.5 on 0). The bank keeps
 * that whole step and the half step lives in FUJIMOD/SETTINGS.JSN ("highlight" / "shadow", the
 * X70 tone-steps names), so no mod value reaches a settings bank, a custom slot or flash.
 *
 * Engine: each body's tone shape blends the curves of the two whole steps around a half step, as the
 * XPP port does (tone_steps_xp4_word gives an axis's state word): xt3-511/engine.c on the X-T3,
 * xpro3-200-xp4/engine.c on the X-Pro3. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "fm_film_xp4.h"
#include "../xpp/tone_steps_xpp.h"
#include "tone_steps_xp4.h"

#define HIGHLIGHT TONE_STEPS_XP4_HIGHLIGHT
#define SHADOW TONE_STEPS_XP4_SHADOW
extern unsigned int setp_apply_row(unsigned int property, unsigned int key);
#define FIRST 10u
#define COUNT 6u

/* Half units of keys 10..15 (+3.5 .. -1.5). */
static const int halves[COUNT] = { 7, 5, 3, 1, -1, -3 };
/* The stock key each stands on (toward zero): +3 +2 +1 0 0 -1. */
static const unsigned int likes[COUNT] = { 1, 2, 3, 4, 4, 5 };

X70_SHARED volatile struct tone_steps_xp4 tone_steps_xt3 = { .status = { -2, -2 } };

static int extra(unsigned int key) { return key >= FIRST && key < FIRST + COUNT; }
static unsigned int setting_of(unsigned int axis) { return axis ? SHADOW : HIGHLIGHT; }

/* The extra key only while the stock value underneath is the one it stands on: a recalled
 * C1-C7 profile, a Q-menu whole step or an SD-card-less boot gives stock's value. */
static unsigned int current_of(unsigned int axis)
{
    unsigned int key = tone_steps_xt3.value[axis];
    if (!tone_steps_xt3.enabled[axis] || !extra(key) ||
        x70_settings_current_stock(setting_of(axis)) != likes[key - FIRST])
        return X70_MOD_VALUE_NONE;
    return key;
}

static void apply_of(unsigned int axis, unsigned int key)
{
    if (!extra(key)) return;
    x70_settings_apply_stock(setting_of(axis), likes[key - FIRST]);
    tone_steps_xt3.enabled[axis] = 1;
    tone_steps_xt3.value[axis] = key;
}

static void clear_of(unsigned int axis, unsigned int key)
{
    tone_steps_xt3.enabled[axis] = 0;
    tone_steps_xt3.value[axis] = key;
}

static unsigned int highlight_current(void *unused) { (void)unused; return current_of(0); }
static unsigned int shadow_current(void *unused) { (void)unused; return current_of(1); }
static void highlight_apply(void *unused, unsigned int key) { (void)unused; apply_of(0, key); }
static void shadow_apply(void *unused, unsigned int key) { (void)unused; apply_of(1, key); }
static void highlight_clear(void *unused, unsigned int key) { (void)unused; clear_of(0, key); }
static void shadow_clear(void *unused, unsigned int key) { (void)unused; clear_of(1, key); }

XPP_MENU_TEXT(tone_xt3_p35_text, "+3.5");
XPP_MENU_TEXT(tone_xt3_p25_text, "+2.5");
XPP_MENU_TEXT(tone_xt3_p15_text, "+1.5");
XPP_MENU_TEXT(tone_xt3_p05_text, "+0.5");
XPP_MENU_TEXT(tone_xt3_m05_text, "-0.5");
XPP_MENU_TEXT(tone_xt3_m15_text, "-1.5");
static const struct xpp_menu_stock_label labels[COUNT] = {
    { &tone_xt3_p35_text, 0, 0, 0, 0 },
    { &tone_xt3_p25_text, 0, 0, 0, 0 },
    { &tone_xt3_p15_text, 0, 0, 0, 0 },
    { &tone_xt3_p05_text, 0, 0, 0, 0 },
    { &tone_xt3_m05_text, 0, 0, 0, 0 },
    { &tone_xt3_m15_text, 0, 0, 0, 0 },
};
/* Between a half step and the whole step it stands on the stock value does not change, so stock
 * would not build live view again. */
XPP_MENU_STOCK_ROWS(tone_xt3_highlight_rows, highlight_tone, FIRST, likes, labels, .refresh = FM_FilmXp4_rebuildLive);
XPP_MENU_STOCK_ROWS(tone_xt3_shadow_rows, shadow_tone, FIRST, likes, labels, .refresh = FM_FilmXp4_rebuildLive);

/* The X70 tone-steps names, so a recipe written on either body reads the same. */
static const char *const half_names[COUNT] = { "+3.5", "+2.5", "+1.5", "+0.5", "-0.5", "-1.5" };
X70_STOCK_CHOICE(tone_xt3_highlight, HIGHLIGHT, FIRST, "highlight", half_names,
    .current = highlight_current, .apply = highlight_apply, .clear = highlight_clear);
X70_STOCK_CHOICE(tone_xt3_shadow, SHADOW, FIRST, "shadow", half_names,
    .current = shadow_current, .apply = shadow_apply, .clear = shadow_clear);

static void init(void)
{
    tone_steps_xt3.status[0] = tone_xt3_highlight_register();
    tone_steps_xt3.status[1] = tone_xt3_shadow_register();
}
FM_ON(FM_BootSettings, init);

/* The state word (tone_steps_xpp.h) of an axis (0 HIGHLIGHT, 1 SHADOW): 0 unless a half step is current. */
int tone_steps_xp4_word(unsigned int axis)
{
    unsigned int key = current_of(axis);
    return extra(key) ? tone_steps_word(halves[key - FIRST]) : 0;
}

/* TONE CURVE's values in half units (tone_steps_xpp.h; Focal's screen applies the key itself). On the ui task. */
unsigned int tone_steps_xp4_key(int half)
{
    return half % 2 ? FIRST + (unsigned int)(halves[0] - half) / 2u : (unsigned int)tone_steps_key_of_value(half / 2);
}

int tone_steps_xpp_current(unsigned int axis, unsigned int key)
{
    return tone_steps_current_of(tone_steps_xp4_word(axis), key);
}

/* Through lib/menu's apply hook, which hands an extra key to apply_of and ends one before a stock key. */
int tone_steps_xpp_select(unsigned int axis, int half)
{
    if (axis >= TONE_STEPS_AXES || !tone_steps_valid(half)) return 0;
    setp_apply_row(setting_of(axis), tone_steps_xp4_key(half));
    return tone_steps_xpp_current(axis, x70_settings_current_stock(setting_of(axis))) == half;
}

/* The extra key an axis's custom-setting slot keeps (0 for none), and its recall. */
int tone_steps_xp4_extra_get(unsigned int axis)
{
    unsigned int key = current_of(axis);
    return key == X70_MOD_VALUE_NONE ? 0 : (int)key;
}

void tone_steps_xp4_extra_set(unsigned int axis, int value)
{
    if (!extra((unsigned int)value)) { tone_steps_xt3.enabled[axis] = 0; return; }
    apply_of(axis, (unsigned int)value);
}
