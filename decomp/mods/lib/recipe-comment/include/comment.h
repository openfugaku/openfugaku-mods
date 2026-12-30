/* The text of a photo's recipe comment. Pure formatting with no firmware
 * calls, so tests/driver.c compiles it on the host. */
#ifndef RECIPE_EXIF_COMMENT_H
#define RECIPE_EXIF_COMMENT_H

#include "fm_recipe_in_use_values.h"

/* EXIF UserComment is ASCII-prefixed text. The camera's own playback parser
 * keeps the first 256 bytes of the value, so the whole value stays below that. */
#define RECIPE_EXIF_PREFIX_SIZE 8
#define RECIPE_EXIF_VALUE_MAX 248
#define RECIPE_EXIF_TEXT_MAX (RECIPE_EXIF_VALUE_MAX - RECIPE_EXIF_PREFIX_SIZE)

/* Writes the UserComment value (prefix and text, no terminator) and returns
 * its length, at most RECIPE_EXIF_VALUE_MAX. */
int recipe_exif_comment(unsigned char *value, const struct FM_RecipeInUse *fields);

/* Parsed identity fields from a FujiMod Recipe EXIF UserComment. */
struct recipe_exif_parsed {
    char name[64];
    char film[32];
    int has_film;
    int is_custom;
    int edited;
};

/* Parses an EXIF UserComment value (with or without the 8-byte "ASCII\0\0\0"
 * prefix). Returns 1 when it carries the "FujiMod Recipe: " prefix, else 0. */
int recipe_exif_parse(const unsigned char *value, unsigned int length,
                      struct recipe_exif_parsed *out);

#endif
