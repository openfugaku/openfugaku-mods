#ifndef RECIPES_UPGRADE_H
#define RECIPES_UPGRADE_H

/* A recipe document of schema version 1 rewritten as version 2.
 *
 * Fujimod 0.3.1 and older saved version 1: flat names ("wb_kelvin"), "on" and
 * "off" for switches, ISO as a number. Those files name no version when the
 * camera wrote them, so the old names identify them. Every reader of a recipe
 * file calls this right after the read and before any parse; nothing is
 * written to the SD card.
 *
 * Returns the length of the version 2 text in `out`, 0 when `text` is already
 * version 2 (`out` untouched), -16 while the shared JSON workspace is busy,
 * -22 when it is not a recipe document, or -28 when it does not fit.
 * `out` may be `text`. An ISO of 0, 64 or 80 has no version 2 value: the field
 * is left out, so the recipe has the default ISO. */
int FM_RecipeUpgrade(const char *text, int length, char *out, int capacity);

#endif
