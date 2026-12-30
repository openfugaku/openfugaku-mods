/* Host check of the X-Processor 4 QR document (../xp4/document.c): every setting is written, at its default too, and
 * settings that have no recipe value give no document. The recipe schema's parser reads every document back. */
#include "fm_recipe_codes.h"
#include "../xp4/document.h"
#include "../share.h"
#include "recipe.h"

#include <assert.h>
#include <string.h>

enum {
    ALL = RecipesXp4_FILM | RecipesXp4_DR | RecipesXp4_WB | RecipesXp4_SHIFT | RecipesXp4_COLOR |
          RecipesXp4_HIGHLIGHT_TENTHS | RecipesXp4_SHADOW_TENTHS | RecipesXp4_SHARPNESS | RecipesXp4_NR | RecipesXp4_GRAIN |
          RecipesXp4_CHROME
};

static char out[FM_RECIPE_QR_MAX_JSON_BYTES + 1];

static int has(const char *text) { return strstr(out, text) != 0; }

static RecipesXp4_Recipe defaults(void)
{
    RecipesXp4_Recipe r;
    memset(&r, 0, sizeof r);
    r.film_key = 1;     /* PROVIA */
    r.present = ALL;
    return r;
}

/* The document says what the settings are to the parser every recipe goes through. */
static void check_parsed(const RecipesXp4_Recipe *r, const char *name, int length)
{
    static settings_recipe_t value;
    assert(!json_parse_settings_recipe_with_len(out, (size_t)length, &value));
    assert(value.schema_version == 2 && !strcmp(value.name, name) && !strcmp(value.film_simulation, FM_RecipeCode_filmName(r->film_key)));
    assert(value.dynamic_range == (r->dr == 100 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_100 :
                                   r->dr == 200 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_200 :
                                   r->dr == 400 ? SETTINGS_RECIPE_DYNAMIC_RANGE_DR_400 :
                                                  SETTINGS_RECIPE_DYNAMIC_RANGE_DR_AUTO));
    assert((int)value.white_balance.mode == r->wb + 1);      /* RecipesXp4_WB_* is the schema's list without UNSET */
    assert(r->wb != RecipesXp4_WB_KELVIN || value.white_balance.kelvin == r->kelvin);
    assert(value.white_balance.shift_red == r->shift_r && value.white_balance.shift_blue == r->shift_b);
    assert(value.color == r->color && value.sharpness == r->sharpness && value.noise_reduction == r->nr);
    assert(value.highlight == r->highlight_tenths / 10.0 && value.shadow == r->shadow_tenths / 10.0);
    assert((int)value.grain.roughness == r->grain + 1 && (int)value.grain.size == r->grain_large + 1);
    assert((int)value.color_chrome_effect == r->chrome + 1);
}

static int document(const RecipesXp4_Recipe *r, const char *name)
{
    int length = FM_RecipeQr_document(out, sizeof out, r, name);
    assert(!length || (int)strlen(out) == length);
    if (length) check_parsed(r, name, length);
    return length;
}

static void check_defaults_are_written(void)
{
    RecipesXp4_Recipe r = defaults();
    assert(document(&r, "Custom"));
    assert(has("\"schema_version\":2") && has("\"name\":\"Custom\"") && has("\"film_simulation\":\"Provia\""));
    assert(has("\"dynamic_range\":\"dr_auto\"") && has("\"white_balance\":{\"mode\":\"auto\""));
    assert(has("\"shift_red\":0") && has("\"shift_blue\":0"));
    assert(has("\"highlight\":0") && has("\"shadow\":0") && has("\"color\":0"));
    assert(has("\"sharpness\":0") && has("\"noise_reduction\":0"));
    assert(has("\"grain\":{\"roughness\":\"off\"") && has("\"color_chrome_effect\":\"off\""));
}

static void check_values(void)
{
    RecipesXp4_Recipe r = defaults();
    strcpy(r.film_name, "Classic Neg.");    /* the name the EXIF comment writes: not a recipe file's */
    r.film_key = 0x11;
    r.dr = 200;
    r.wb = RecipesXp4_WB_DAYLIGHT;
    r.shift_r = 3;
    r.shift_b = -2;
    r.color = 2;
    r.highlight_tenths = -15;
    r.shadow_tenths = 10;
    r.sharpness = -1;
    r.nr = -2;
    r.grain = 2;
    r.grain_large = 1;
    r.chrome = 1;
    assert(document(&r, "Kodak \"Gold\""));
    assert(has("\"name\":\"Kodak \\\"Gold\\\"\"") && has("\"film_simulation\":\"Classic Negative\""));
    assert(has("\"dynamic_range\":\"dr200\"") && has("\"white_balance\":{\"mode\":\"daylight\""));
    assert(has("\"shift_red\":3") && has("\"shift_blue\":-2"));
    assert(has("\"highlight\":-1.5") && has("\"shadow\":1") && has("\"color\":2"));
    assert(has("\"sharpness\":-1") && has("\"noise_reduction\":-2"));
    assert(has("\"roughness\":\"strong\"") && has("\"size\":\"large\""));
    assert(has("\"color_chrome_effect\":\"weak\""));
}

static void check_unreported_settings_give_no_document(void)
{
    RecipesXp4_Recipe r = defaults();
    unsigned int bit;
    for (bit = 1; bit <= RecipesXp4_SHADOW_TENTHS; bit <<= 1)
        if (ALL & bit) {
            r.present = ALL & ~bit;
            assert(!document(&r, "Custom"));
        }
    r.present = ALL;
    r.film_key = RECIPES_XP4_FILM_NONE;
    assert(!document(&r, "Custom"));
    r.film_key = 1;
    r.wb = RecipesXp4_WB_KELVIN;
    assert(!document(&r, "Custom"));
    r.present |= RecipesXp4_KELVIN;
    r.kelvin = 5200;
    assert(document(&r, "Custom") && has("\"mode\":\"kelvin\"") && has("\"kelvin\":5200"));
}

static void check_every_choice(void)
{
    RecipesXp4_Recipe r = defaults();
    int i;
    r.present |= RecipesXp4_KELVIN;
    r.kelvin = 10000;
    for (i = 0; i <= RecipesXp4_WB_CUSTOM_3; ++i) {
        r.wb = (unsigned char)i;
        r.dr = (short)(i % 4 == 3 ? 400 : i % 4 * 100);
        r.grain = (unsigned char)(i % 3);
        r.chrome = (unsigned char)(2 - i % 3);
        assert(document(&r, "Custom"));
    }
    for (i = -20; i <= 40; i += 5) {
        r.highlight_tenths = (signed char)i;
        r.shadow_tenths = (signed char)(20 - i);
        r.color = r.sharpness = r.nr = (signed char)(i / 10);
        r.shift_r = (signed char)(i / 5 > 9 ? 9 : i / 5);
        r.shift_b = (signed char)-r.shift_r;
        assert(document(&r, "Custom"));
    }
}

static void check_no_room(void)
{
    RecipesXp4_Recipe r = defaults();
    char small[32];
    assert(!FM_RecipeQr_document(small, sizeof small, &r, "Custom"));
}

int main(void)
{
    check_defaults_are_written();
    check_values();
    check_unreported_settings_give_no_document();
    check_every_choice();
    check_no_room();
    return 0;
}
