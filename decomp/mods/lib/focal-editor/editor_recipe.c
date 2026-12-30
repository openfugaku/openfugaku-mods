#include "editor_recipe.h"
#include <string.h>

void FM_EditorRecipe_encode(const struct FM_EditorRecipe *r, char out[FM_ED_RECIPE_TEXT_MAX])
{
    static const char HEX[] = "0123456789abcdef";
    for (unsigned int i = 0; i < r->size; ++i) {
        out[2 * i] = HEX[r->data[i] >> 4];
        out[2 * i + 1] = HEX[r->data[i] & 15u];
    }
    out[2u * r->size] = 0;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int FM_EditorRecipe_decode(const char *text, struct FM_EditorRecipe *r)
{
    struct FM_EditorRecipe out;
    unsigned int n = 0;
    for (; text[2 * n] && n < FM_ED_RECIPE_GRADE_BYTES; ++n) {
        const int hi = hex_value(text[2 * n]), lo = hi < 0 ? -1 : hex_value(text[2 * n + 1]);
        if (lo < 0) return 0;
        out.data[n] = (uint8_t)(hi << 4 | lo);
    }
    if (text[2 * n] ||
        (n != FM_ED_RECIPE_V1_BYTES && n != FM_ED_RECIPE_BYTES && n != FM_ED_RECIPE_LUT_BYTES &&
         n != FM_ED_RECIPE_GRADE_BYTES) ||
        out.data[0] != (n == FM_ED_RECIPE_V1_BYTES ? 1 : 2)) return 0;
    out.size = (uint8_t)n;
    *r = out;
    return 1;
}
