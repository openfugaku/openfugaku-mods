/* The recipe files of the SD card: where they are and which names count
 * (README.md). */
#ifndef FM_RECIPE_NAMES_H
#define FM_RECIPE_NAMES_H

#include <stdbool.h>

#define FM_RECIPE_FILE_NAME 13      /* 8.3 with the terminator */
#ifndef FM_RECIPE_FILE_BYTES        /* a target with room for longer files defines its own */
#define FM_RECIPE_FILE_BYTES 2048   /* a larger file is not a recipe */
#endif
#define FM_RECIPE_NAME 64           /* a recipe's own name, with the terminator */

/* In the order they are listed. A file name in both is the first folder's.
 * New files go to CSETTING. */
enum FM_RecipeFolder { FM_RECIPE_CSETTING, FM_RECIPE_RECIPES, FM_RECIPE_FOLDERS };
const char *FM_RecipeFolder_path(int folder);

/* NAME.JSN or NAME.JSO, 1 to 8 name characters, in either case. */
bool FM_RecipeFile_valid(const char *file);
void FM_RecipeFile_upper(char *file);
/* Equal as recipe and film names are compared: without case, '-' as ' '. */
bool FM_RecipeName_equal(const char *a, const char *b);
/* 1 to capacity-1 printable ASCII characters, copied to `out`. */
bool FM_RecipeName_copy(char *out, const char *name, int capacity);

#endif
