#include "fm_settings_recipe_exif.h"
#include "recipe_exif.generated.h"

bool FM_RecipeExifDecode(const char *text, size_t length, int *enabled)
{
    settings_recipe_exif_t saved;
    if (json_parse_settings_recipe_exif_with_len(text, length, &saved))
        return false;
    *enabled = saved.enabled;
    return true;
}

int FM_RecipeExifEncode(int enabled, struct x70_json_writer *writer)
{
    settings_recipe_exif_t saved;
    json_defaults_settings_recipe_exif(&saved);
    saved.enabled = enabled != 0;
    return json_emit_settings_recipe_exif(&saved, 0, writer);
}
