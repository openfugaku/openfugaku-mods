#ifndef FM_RECIPE_IN_USE_VALUES_H
#define FM_RECIPE_IN_USE_VALUES_H

#define FM_RECIPE_ABSENT (-1000)

/* The loaded recipe's name and the settings in use now, so a recipe changed
 * after loading reads as it stands. A setting the body cannot report is
 * FM_RECIPE_ABSENT (strings: null). Tone, color, sharpness, noise reduction
 * and white balance shifts are signed steps; grain, Color Chrome, halation and
 * priority levels are 0 for off. */
struct FM_RecipeInUse {
    const char *name;            /* null: no recipe is active */
    int edited;                  /* set: a setting of the named recipe was changed after it was loaded */
    const char *film;            /* its display name */
    int dynamic_range;           /* 1 DR100, 2 DR200, 3 DR400, 0 DR-Auto */
    int white_balance;           /* index into the recipe white balance list */
    int kelvin;
    int red, blue;
    int highlight, shadow, color, sharpness, noise_reduction;
    int tones_in_tenths;         /* highlight and shadow use tenths when set */
    int grain_roughness;         /* 0 off, 1 weak, 2 strong */
    int grain_size;              /* 0 small, 1 large */
    int grain_size_unknown;      /* omit size suffix when stock size mapping is unverified */
    int chrome_effect, chrome_blue; /* 0 off, 1 weak, 2 strong */
    int halation_strength;       /* 0 off, 1 weak .. 4 ultra */
    int halation_color;          /* 0 warm, 1 neutral, 2 red */
    int halation_size;           /* 0 realistic, 1 medium, 2 large */
    const char *tone, *mono;     /* tone-effects' recipe texts; null or "" when off */
    int priority;                /* D RANGE PRIORITY: 0 off, 1 auto, 2 weak, 3 strong */
    int mist_type;               /* MIST FILTER: 0 black, 1 white, 2 warm */
    int mist_grade;              /* 0 off, 1 1/8, 2 1/4, 3 1/2, 4 1 */
    char tone_text[97], mono_text[16]; /* where the answer keeps the texts it forms */
};

#endif
