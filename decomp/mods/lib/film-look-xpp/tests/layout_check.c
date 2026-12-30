/* generate.py's tables and the SD card film conversion write this layout by position. */
#include <stddef.h>
#include "target/fm_film_look.h"

_Static_assert(sizeof(struct xt20_film_recipe) == 224, "a recipe's size");
_Static_assert(offsetof(struct xt20_film_recipe, matrix) == 8 && offsetof(struct xt20_film_recipe, points) == 54, "");
_Static_assert(offsetof(struct FM_FilmLook, recipe) == 0, "a look starts with its recipe");
int main(void) { return 0; }
