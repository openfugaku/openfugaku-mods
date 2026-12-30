#include <stddef.h>
#include <string.h>
#include "fm_json.h"
#include "x70_json.h"
#include "fm_recipe_places.h"

char *FM_RecipePlaces_slot(settings_recipes_t *places, int slot)
{
    static const unsigned short offsets[FM_RECIPE_SLOTS] = {
        offsetof(settings_recipes_t, c1), offsetof(settings_recipes_t, c2), offsetof(settings_recipes_t, c3),
        offsetof(settings_recipes_t, c4), offsetof(settings_recipes_t, c5), offsetof(settings_recipes_t, c6),
        offsetof(settings_recipes_t, c7),
    };
    return slot >= 1 && slot <= FM_RECIPE_SLOTS ? (char *)places + offsets[slot - 1] : 0;
}

int FM_RecipePlaces_decode(const char *text, int length, settings_recipes_t *places)
{
    int slot;
    if (json_parse_settings_recipes_with_len(text, (size_t)length, places)) return -22;
    for (slot = 1; slot <= FM_RECIPE_SLOTS; ++slot) {
        const char *file = FM_RecipePlaces_slot(places, slot);
        if (file[0] && !FM_RecipeFile_valid(file)) return -22;
    }
    if (!FM_RecipeFile_valid(places->current)) places->current[0] = 0;
    return 0;
}

static int split(const char *names, enum FM_RecipeMark mark, int (*add)(enum FM_RecipeMark, const char *))
{
    for (;;) {
        char file[FM_RECIPE_FILE_NAME];
        size_t n;
        int status;
        while (*names == ' ') ++names;
        if (!*names) return 0;
        for (n = 0; names[n] && names[n] != ' '; ++n) {}
        if (n >= sizeof file) return -22;
        memcpy(file, names, n);
        file[n] = 0;
        names += n;
        if (!FM_RecipeFile_valid(file)) return -22;
        status = add(mark, file);
        if (status < 0) return status;
    }
}

int FM_RecipeMarks_decode(const char *text, int length, unsigned int wanted, char *names, int capacity,
                          int (*add)(enum FM_RecipeMark, const char *file))
{
    static const char *const keys[FM_RECIPE_MARKS] = {"favorites", "hidden", "order"};
    int status[FM_RECIPE_MARKS], start[FM_RECIPE_MARKS], size[FM_RECIPE_MARKS], mark, result;
    result = x70_json_sections(text, length, keys, FM_RECIPE_MARKS, status, start, size);
    if (result) return result;
    for (mark = 0; mark < FM_RECIPE_MARKS; ++mark) {
        if (!status[mark] || !(wanted >> mark & 1)) continue;
        if (status[mark] != 1 || text[start[mark] - 1] != '"') return -22;
        if (FM_JsonDecodeString(text + start[mark], size[mark], names, capacity) < 0) return -28;
        result = split(names, (enum FM_RecipeMark)mark, add);
        if (result < 0) return result;
    }
    return 0;
}
