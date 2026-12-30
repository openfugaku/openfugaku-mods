#include "fm_recipe_document.h"

#define AT(iso) (SETTINGS_RECIPE_SHOOTING_ISO_##iso - SETTINGS_RECIPE_SHOOTING_ISO_UNSET)
static const unsigned short speeds[] = {
    [AT(100)] = 100, [AT(125)] = 125, [AT(160)] = 160, [AT(200)] = 200, [AT(250)] = 250, [AT(320)] = 320,
    [AT(400)] = 400, [AT(500)] = 500, [AT(640)] = 640, [AT(800)] = 800, [AT(1000)] = 1000, [AT(1250)] = 1250,
    [AT(1600)] = 1600, [AT(2000)] = 2000, [AT(2500)] = 2500, [AT(3200)] = 3200, [AT(4000)] = 4000, [AT(5000)] = 5000,
    [AT(6400)] = 6400, [AT(8000)] = 8000, [AT(10000)] = 10000, [AT(12800)] = 12800, [AT(25600)] = 25600,
    [AT(51200)] = 51200,
};
enum { SPEEDS = sizeof speeds / sizeof speeds[0] };

int FM_RecipeIso_value(settings_recipe_shooting_iso_t iso)
{
    const unsigned int at = (unsigned int)iso - SETTINGS_RECIPE_SHOOTING_ISO_UNSET;
    if (iso >= SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1 && iso <= SETTINGS_RECIPE_SHOOTING_ISO_AUTO_3)
        return -1 - (int)(iso - SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1);
    return at < SPEEDS ? speeds[at] : 0;
}

settings_recipe_shooting_iso_t FM_RecipeIso_choice(int value)
{
    if (value < 0 && value >= -3)
        return (settings_recipe_shooting_iso_t)(SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1 - 1 - value);
    for (unsigned int at = 0; value > 0 && at < SPEEDS; ++at)
        if (speeds[at] == value) return (settings_recipe_shooting_iso_t)(SETTINGS_RECIPE_SHOOTING_ISO_UNSET + at);
    return SETTINGS_RECIPE_SHOOTING_ISO_UNSET;
}
