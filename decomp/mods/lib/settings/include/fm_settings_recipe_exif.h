#ifndef FM_SETTINGS_RECIPE_EXIF_H
#define FM_SETTINGS_RECIPE_EXIF_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;
bool FM_RecipeExifDecode(const char *text, size_t length, int *enabled);
int FM_RecipeExifEncode(int enabled, struct x70_json_writer *writer);

#endif
