#include "fm_recipe_bundle_json.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define EXPECT(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static int lut(const char *json) { return FM_RecipeBundle_needsLut(json, strlen(json)); }

static void set_film(const char *before, const char *after)
{
    char text[128];
    size_t length = strlen(before);
    strcpy(text, before);
    EXPECT(FM_RecipeBundle_setFilm(text, &length, sizeof text, "201GOLD.JSN"));
    EXPECT(!strcmp(text, after) && length == strlen(after));
}

int main(void)
{
    static const char doc[] = "{\"x\":{\"name\":\"inner\"},\"y\":\"name\",\"name\" : \"A \\\"b\\\"\",\"n\":1}";
    char out[32];
    EXPECT(FM_RecipeBundle_string(doc, strlen(doc), "name", out, sizeof out) && !strcmp(out, "A \"b\""));
    EXPECT(!FM_RecipeBundle_string(doc, strlen(doc), "name", out, 5));
    EXPECT(!FM_RecipeBundle_string(doc, strlen(doc), "n", out, sizeof out));
    EXPECT(!FM_RecipeBundle_string("{\"name\":\"cut", 12, "name", out, sizeof out));

    EXPECT(lut("{\"lut\":\"LOOK.CUB\"}") && lut("{\"lut\":{\"source\":\"sd\",\"path\":\"A.LUT\"}}") && lut("{\"film_simulation\":\"lut:12\"}"));
    EXPECT(lut("{\"film_simulation\":\"X.CUBE\"}"));
    EXPECT(!lut("{\"lut\":{\"source\":\"none\",\"amount\":80}}") && !lut("{\"lut\":{\"amount\":80},\"a\":{\"source\":\"sd\"}}"));
    EXPECT(!lut("{\"lut\":\"Off\"}") && !lut("{\"lut\":\"\"}") && !lut("{\"lut\":null}") && !lut("{\"a\":{\"lut\":\"X\"}}"));
    EXPECT(!lut("{\"film_simulation\":\"201GOLD.JSN\"}"));
    /* A name too long to compare is no neutral one. */
    EXPECT(lut("{\"lut\":\"0123456789012345678901234567890123456789012345678901234567890123456789\"}"));

    EXPECT(FM_RecipeBundle_filmId("201GOLD.JSN") == 201 && FM_RecipeBundle_filmId("215A.jso") == 215);
    EXPECT(FM_RecipeBundle_filmId("199GOLD.JSN") < 0 && FM_RecipeBundle_filmId("216GOLD.JSN") < 0);
    EXPECT(FM_RecipeBundle_filmId("201GOLD.LUT") < 0 && FM_RecipeBundle_filmId("Astia") < 0);
    EXPECT(FM_RecipeBundle_filmId("") < 0 && FM_RecipeBundle_fileId("201GOLD.LUT") == 201);

    FM_RecipeBundle_filmFile(203, "{\"name\":\"My gold 400\"}", 22, out);
    EXPECT(!strcmp(out, "203MYGOL.JSN"));
    FM_RecipeBundle_filmFile(203, "{\"name\":\"--\"}", 13, out);
    EXPECT(!strcmp(out, "203FILM.JSN"));

    set_film("{\"film_simulation\":\"200A.JSN\",\"color\":1}", "{\"film_simulation\":\"201GOLD.JSN\",\"color\":1}");
    set_film("{\"color\":1}", "{\"film_simulation\":\"201GOLD.JSN\",\"color\":1}");
    set_film("{ }", "{\"film_simulation\":\"201GOLD.JSN\" }");
    {
        char small[24] = "{\"film_simulation\":\"\"}";
        size_t length = strlen(small);
        EXPECT(!FM_RecipeBundle_setFilm(small, &length, sizeof small, "201GOLD.JSN") && length == 22);
    }
    if (!failures) puts("recipe bundle json passed");
    return failures != 0;
}
