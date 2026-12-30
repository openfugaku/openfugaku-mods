#ifndef FOCAL_LOOK_H
#define FOCAL_LOOK_H

/* The looks a body's Focal screens can take: a theme (colors, row finish) and
 * a text size, chosen apart from each other. A look is written over a base
 * theme, which keeps the body's own artwork, geometry and motion. */

#include "focal_components.h"

enum Focal_LookTheme { FOCAL_LOOK_DEFAULT, FOCAL_LOOK_FUJI_DARK, FOCAL_LOOK_THEMES };
enum Focal_LookSize { FOCAL_LOOK_SMALL, FOCAL_LOOK_NORMAL, FOCAL_LOOK_LARGE, FOCAL_LOOK_SIZES };

/* Where the theme is used. Playback's pages and a drawer keep a page-colored
 * title; a drawer is narrower than a page, so its text grows less. */
enum Focal_LookPlace { FOCAL_LOOK_MENU, FOCAL_LOOK_PLAYBACK, FOCAL_LOOK_DRAWER, FOCAL_LOOK_PLACES };

/* Unknown values read as the first theme and the normal size. */
void Focal_Look_apply(struct Focal_Theme *theme, unsigned int look, unsigned int size,
                      enum Focal_LookPlace place);

#endif
