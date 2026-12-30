#include <string.h>
#include "fm_recipe_names.h"

const char *FM_RecipeFolder_path(int folder)
{
    return folder == FM_RECIPE_CSETTING ? "FUJIMOD\\CSETTING" : "FUJIMOD\\RECIPES";
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

bool FM_RecipeName_equal(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a == '-' ? ' ' : lower(*a), y = *b == '-' ? ' ' : lower(*b);
        if (x != y) return false;
    }
    return *a == *b;
}

bool FM_RecipeName_copy(char *out, const char *name, int capacity)
{
    int n = 0;
    for (; name[n]; ++n)
        if (n >= capacity - 1 || name[n] < 32 || name[n] > 126) return false;
    if (!n) return false;
    memcpy(out, name, (size_t)n + 1);
    return true;
}

bool FM_RecipeFile_valid(const char *file)
{
    int n = 0;
    for (; file[n] && file[n] != '.'; ++n)
        if (n == 8 || (unsigned char)file[n] <= ' ' || strchr("/\\:*?", file[n])) return false;
    return n && file[n] == '.' &&
        (FM_RecipeName_equal(file + n + 1, "jsn") || FM_RecipeName_equal(file + n + 1, "jso"));
}

void FM_RecipeFile_upper(char *file)
{
    for (; *file; ++file)
        if (*file >= 'a' && *file <= 'z') *file = (char)(*file - 32);
}
