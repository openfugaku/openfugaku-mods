/* The recipe in use for other mods (lib/recipe-in-use): the loaded recipe's
 * name and the live settings, as a recipe captures them. */
#include <string.h>
#include "recipes.h"
#include "fm_custom_setting.h"
#include "fm_films.h"
#include "fm_recipe_in_use.h"

/* The live settings as recipe values; one workspace, for the caller's task. */
static struct recipe live;

static int value_of(int key, int fallback)
{
    return FM_BITS_TEST(live.present,key) ? live.values[key] : fallback;
}

/* A recipe holds an SD card film's file name; its display name is answered. */
static const char *film_name(void)
{
    static FM_Film film;
    int id;
    if (!FM_BITS_TEST(live.present, RECIPE_FILM)) return 0;
    id = FM_Films_lookup(live.film);
    if (id >= 0 && FM_Films_describe((FM_FilmId)id, &film) && film.source == FM_FILMS_SD_CARD && film.label[0])
        return film.label;
    return live.film;
}

static void in_use(const struct FM_RecipeInUseQuery *query)
{
    struct FM_RecipeInUse *fields = query->recipe;
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    const struct recipe *loaded = recipes_loaded_recipe();
    int current = recipes_current();
    fields->name = loaded ? loaded->name : 0;
    fields->edited = loaded && current >= 0 && recipes_differences(current, 0) != 0;
    recipes_capture(&live, "live", 0);
    fields->film = film_name();
    fields->dynamic_range = value_of(RECIPE_DR, FM_RECIPE_ABSENT);
    fields->white_balance = value_of(RECIPE_WB, FM_RECIPE_ABSENT);
    fields->kelvin = value_of(RECIPE_KELVIN, 0);
    fields->red = value_of(RECIPE_RED, FM_RECIPE_ABSENT);
    fields->blue = value_of(RECIPE_BLUE, FM_RECIPE_ABSENT);
    fields->highlight = value_of(RECIPE_HIGHLIGHT, FM_RECIPE_ABSENT);
    fields->shadow = value_of(RECIPE_SHADOW, FM_RECIPE_ABSENT);
    fields->color = value_of(RECIPE_COLOR, FM_RECIPE_ABSENT);
    fields->sharpness = value_of(RECIPE_SHARPNESS, FM_RECIPE_ABSENT);
    fields->noise_reduction = value_of(RECIPE_NR, FM_RECIPE_ABSENT);
    if (FM_CustomSetting_current(FM_CUSTOM_GRAIN_EFFECT, values)) {
        fields->grain_roughness = values[0];
        fields->grain_size = values[1];
    }
    if (FM_CustomSetting_current(FM_CUSTOM_COLOR_CHROME, values)) {
        fields->chrome_effect = values[0];
        fields->chrome_blue = values[1];
    }
    if (FM_CustomSetting_current(FM_CUSTOM_HALATION, values)) {
        fields->halation_strength = values[0];
        fields->halation_color = values[1];
        fields->halation_size = values[2];
    }
    if (FM_CustomSetting_current(FM_CUSTOM_D_RANGE_PRIORITY, values)) fields->priority = values[0];
}
FM_ON(FM_RecipeInUseQuery, in_use);

static void name_asked(const struct FM_RecipeNameQuery *query)
{
    *query->name = recipes_active_name();
}
FM_ON(FM_RecipeNameQuery, name_asked);
