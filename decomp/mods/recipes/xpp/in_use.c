/* The recipe in use for other mods (lib/recipe-in-use) on X-Processor Pro: the loaded recipe's
 * name and the settings the camera has now, in the X70's terms. */
#include <string.h>
#include "recipes_xpp.h"
#include "fm_recipe_in_use.h"

#ifdef XPP_RECIPE_EXIF
static int stock_value_of(int field, int *value)
{
    int key = rx_current_key(field);
    return key >= 0 && rx_key_value(field, key, value);
}

#ifdef XPP_RECIPES_FILES
extern int FM_DRangePriority_recipeHeldKey(unsigned int setting) __attribute__((weak));

static int tone_tenths(int field, unsigned int setting)
{
    int value;
    /* Priority's stills use its integer stock value while the manual fraction is held. */
    if (FM_DRangePriority_recipeHeldKey && FM_DRangePriority_recipeHeldKey(setting) >= 0)
        return stock_value_of(field, &value) ? value : FM_RECIPE_ABSENT;
    return rx_current_value(field, &value) ? value : FM_RECIPE_ABSENT;
}

static void custom_values(struct FM_RecipeInUse *f)
{
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    if (FM_CustomSetting_current(FM_CUSTOM_HALATION, values)) {
        f->halation_strength = values[0];
        f->halation_color = values[1];
        f->halation_size = values[2];
    }
    if (FM_CustomSetting_current(FM_CUSTOM_D_RANGE_PRIORITY, values)) f->priority = values[0];
}
#endif

static int value_of(int field, int *value)
{
#ifdef XPP_RECIPES_FILES
    return rx_current_value(field, value);
#else
    return stock_value_of(field, value);
#endif
}

static int steps(int field)
{
    int v;
    return value_of(field, &v) ? v / 10 : FM_RECIPE_ABSENT;
}

/* A recipe file names an SD card film by its file name (rx_film_name); its display name is answered. */
static const char *film_name(int code)
{
    const char *name = rx_film_isSdCard(code) ? rx_film_display(code) : 0;
    return name && name[0] ? name : rx_film_name(code);
}

/* The recipe files' lists: DR 1/2/3 = 100/200/400, 0 AUTO; WB index of its list, 10 = Kelvin. */
static void in_use(const struct FM_RecipeInUseQuery *query)
{
    static const int wb[] = {2, 4, 0x8006, 0x8001, 0x8002, 0x8003, 6, 8, 0x8008, 0x8009};
    static const int nr[] = {0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000};
    struct FM_RecipeInUse *f = query->recipe;
    int v, i, loaded = rx_loaded, e, b;
    f->name = rx_state == RX_READY && loaded >= 0 && loaded < rx_count ? rx_recipes[loaded].name : 0;
    f->edited = f->name && rx_changed_mask != 0;
    f->film = value_of(RX_FILM, &v) ? film_name(v) : 0;
    f->dynamic_range = !value_of(RX_DR, &v) ? FM_RECIPE_ABSENT : v == 100 ? 1 : v == 200 ? 2 : v == 400 ? 3 : 0;
    /* Custom 3 has no name in the list and stays absent. */
    if (value_of(RX_WB, &v)) {
        if (v == 0x8007) { f->white_balance = 10; f->kelvin = value_of(RX_KELVIN, &v) ? v : 0; }
        else for (i = 0; i < 10; ++i) if (wb[i] == v) f->white_balance = i;
    }
    f->red = value_of(RX_RED, &v) ? v : FM_RECIPE_ABSENT;
    f->blue = value_of(RX_BLUE, &v) ? v : FM_RECIPE_ABSENT;
#ifdef XPP_RECIPES_FILES
    f->tones_in_tenths = 1;
    f->highlight = tone_tenths(RX_HIGHLIGHT, XPP_SETP_HIGHLIGHT);
    f->shadow = tone_tenths(RX_SHADOW, XPP_SETP_SHADOW);
#else
    f->highlight = steps(RX_HIGHLIGHT);
    f->shadow = steps(RX_SHADOW);
#endif
    f->color = steps(RX_COLOR);
    f->sharpness = steps(RX_SHARPNESS);
    if (value_of(RX_NR, &v)) for (i = 0; i < 9; ++i) if (nr[i] == v) f->noise_reduction = i - 4;
    if (value_of(RX_GRAIN, &v) && v >= 1 && v <= 3) f->grain_roughness = v - 1;   /* 1 OFF .. 3 STRONG */
#ifdef XPP_RECIPES_FILES
    custom_values(f);                           /* Grain Effects adds size; absent owners leave stock values. */
#endif
    if (rx_chrome_get(&e, &b)) { f->chrome_effect = e; f->chrome_blue = b; }
    int mist[FM_CUSTOM_SETTING_VALUES_MAX];
    if (FM_CustomSetting_current(FM_CUSTOM_MIST, mist)) { f->mist_type = mist[0]; f->mist_grade = mist[1]; }
    if (x70_tone_recipe_current) {              /* tone-effects' recipe texts */
        unsigned int word = X70_TONE_RECIPE_OFF;
        struct x70_tone_settings tone;
        (void)x70_tone_recipe_current(&word);
        x70_tone_unpack(word, &tone);
        x70_tone_text_format(&tone, f->tone_text, sizeof f->tone_text, f->mono_text, sizeof f->mono_text);
        f->tone = f->tone_text;
        f->mono = f->mono_text;
    }
}
FM_ON(FM_RecipeInUseQuery, in_use);
#endif
