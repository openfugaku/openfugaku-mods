#ifndef FM_RECIPE_BUNDLE_JSON_H
#define FM_RECIPE_BUNDLE_JSON_H

/* What a recipe bundle's two sides need of a recipe's and a card film's JSON text: the QR export, which looks for the
 * film a recipe names, and the import, which gives the film a file of its own. No JSON tree, no camera calls. */
#include <stddef.h>

enum { FM_RECIPE_BUNDLE_FILM_FIRST = 200, FM_RECIPE_BUNDLE_FILM_LAST = 215, FM_RECIPE_BUNDLE_FILM_MAX = 4095,
       FM_RECIPE_BUNDLE_FILE = 13 };

/* The value of a string member of the document itself, not of an object in it: the bytes between its quotes, escapes
 * as written. 0: none. */
int FM_RecipeBundle_findString(const char *json, size_t length, const char *key, size_t *start, size_t *end);
/* The same as text in out, escapes resolved. 0: none, or longer than out. */
int FM_RecipeBundle_string(const char *json, size_t length, const char *key, char *out, size_t capacity);
/* 1 when a recipe or film needs a table that is a file of its own. */
int FM_RecipeBundle_needsLut(const char *json, size_t length);
/* 200..215 for a card film's file name (200NAME.JSN), or -1. */
int FM_RecipeBundle_filmId(const char *name);
/* The film number a file's name begins with, whatever the file is, or -1. */
int FM_RecipeBundle_fileId(const char *name);
/* The file name for a film's document under a number. */
void FM_RecipeBundle_filmFile(int id, const char *film, size_t length, char out[FM_RECIPE_BUNDLE_FILE]);
/* Makes a recipe's document name that file as its film. 0: no room. */
int FM_RecipeBundle_setFilm(char *json, size_t *length, size_t capacity, const char *file);

#endif
