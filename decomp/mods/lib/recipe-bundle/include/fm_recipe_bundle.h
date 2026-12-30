#ifndef FM_RECIPE_BUNDLE_H
#define FM_RECIPE_BUNDLE_H

#include "fm_recipe_bundle_json.h"

/* All calls and `done` are on the UI task. */

/* Keeps a copy of a bundle's film for FM_RecipeBundle_store. 0; -22 no film document, -12 no memory, -16 the last one
 * is still on its way to the card. */
int FM_RecipeBundle_take(const char *film, size_t length);
/* Forgets it, unless it is on its way to the card. */
void FM_RecipeBundle_drop(void);
int FM_RecipeBundle_has(void);
int FM_RecipeBundle_busy(void);
/* What a loader of the card's films (lib/films/files) adds; 0 where there is none. */
struct FM_RecipeBundleLoader {
    int (*taken)(unsigned int id);
    int (*room)(void);                  /* 0: another film and its table would no longer be listed */
    int (*load)(const char *file);
};
/* Puts it on the card. 0 started, or -5 no card that takes files, -16 the card is busy, -12 no memory. `done` hears
 * the end once: 0 with the film's file name, which is that of an identical film when the card had one, or -5 (the card
 * failed) or -28 (no free number). */
int FM_RecipeBundle_store(const struct FM_RecipeBundleLoader *loader, void (*done)(int result, const char *file));
/* Goes on after a finished card job. The library does it on its own; a page that waits calls it too. */
void FM_RecipeBundle_step(void);

#endif
