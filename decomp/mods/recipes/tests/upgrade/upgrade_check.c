/* Each named recipe file through FM_RecipeUpgrade and the strict file check:
 * prints the version 2 text as one line, "current" for a file that needs no
 * conversion, or "error N". */
#include <stdio.h>
#include <string.h>
#include <actions.generated.h>
#include <bindings.generated.h>
#include "upgrade.h"
#include "x70_json.h"
#include "../../../lib/settings/generated/recipe.h"

/* lib/settings/json.c's action and binding name codecs are not part of this check. */
x70_action_t x70_action_from_name(const char *name) { (void)name; return (x70_action_t)0; }
const char *x70_action_name(x70_action_t action) { (void)action; return 0; }
fujimod_binding_t fujimod_binding_from_name(const char *name) { (void)name; return (fujimod_binding_t)0; }

static settings_recipe_t recipe;
static int decode(const char *text, int length)
{
    return json_parse_settings_recipe_with_len(text, (size_t)length, &recipe) ? -22 : 0;
}

int main(int argc, char **argv)
{
    static char text[2049], original[2049], out[2049];
    int i;
    for (i = 1; i < argc; ++i) {
        FILE *file = fopen(argv[i], "rb");
        int length, n;
        if (!file) return 1;
        length = (int)fread(text, 1, sizeof text - 1, file);
        fclose(file);
        text[length] = 0;
        memcpy(original, text, sizeof text);
        n = FM_RecipeUpgrade(text, length, out, sizeof out);
        if (memcmp(text, original, sizeof text)) return 2;           /* the source is only read */
        if (n > 0) {
            if (out[n] || (int)strlen(out) != n) return 3;
            if (FM_RecipeUpgrade(out, n, original, sizeof original)) return 4;       /* once is enough */
            if (FM_RecipeUpgrade(text, length, text, sizeof text) != n || strcmp(text, out)) return 5;
            if (FM_RecipeUpgrade(argv[i], 0, out, sizeof out) != -22) return 6;
        }
        if (n < 0) printf("error %d\n", n);
        else if (x70_json_file_check(n ? out : text, n ? n : length, decode) < 0) puts("error check");
        else {
            char *c;
            for (c = out; n && *c; ++c) if (*c == '\n') *c = ' ';     /* a copied object keeps its line breaks */
            puts(n ? out : "current");
        }
    }
    return 0;
}
