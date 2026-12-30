/* Host driver for comment.c: prints one comment per case for test_comment.py. */
#include <stdio.h>
#include <string.h>
#include "comment.h"

#define A FM_RECIPE_ABSENT

static void print(const char *label, const struct FM_RecipeInUse *fields)
{
    unsigned char value[RECIPE_EXIF_VALUE_MAX + 8];
    int length = recipe_exif_comment(value, fields);
    printf("%s %d %.5s %d ", label, length, value, value[5] | value[6] | value[7]);
    fwrite(value + RECIPE_EXIF_PREFIX_SIZE, 1, length - RECIPE_EXIF_PREFIX_SIZE, stdout);
    printf("\n");
}

int main(void)
{
    struct FM_RecipeInUse f;
    char long_name[200];
    memset(long_name, 'N', sizeof long_name - 1);
    long_name[sizeof long_name - 1] = 0;

    memset(&f, 0, sizeof f);
    f.name = "Reggie's Portra"; f.film = "Classic Chrome"; f.dynamic_range = 3; f.white_balance = 0;
    f.red = 2; f.blue = -4; f.highlight = -1; f.shadow = 1; f.color = 2; f.sharpness = A; f.noise_reduction = A;
    f.grain_roughness = 1; f.grain_size = 0; f.chrome_effect = 2; f.chrome_blue = 0;
    f.halation_strength = 1; f.halation_color = 0;
    print("full", &f);

    memset(&f, 0, sizeof f);
    f.film = "Provia"; f.dynamic_range = 0; f.white_balance = 10; f.kelvin = 5600;
    print("plain", &f);

    f.sharpness = 1; f.noise_reduction = -2; f.grain_roughness = 2; f.grain_size = 1;
    f.chrome_effect = 1; f.chrome_blue = 2; f.halation_strength = 3; f.halation_color = 2; f.halation_size = 2; f.priority = 3;
    f.dynamic_range = 1; f.white_balance = 4;
    f.name = "";
    print("extras", &f);

    memset(&f, 0, sizeof f);
    f.dynamic_range = A; f.white_balance = A; f.tones_in_tenths = 1;
    f.highlight = 5; f.shadow = -15; f.color = 2;
    print("half_tones", &f);
    f.highlight = -5; f.shadow = 20; f.color = 0;
    print("small_negative_and_whole", &f);
    f.highlight = A; f.shadow = 0;
    print("absent_and_zero_tones", &f);

    memset(&f, 0, sizeof f);
    f.dynamic_range = A; f.white_balance = A;
    f.grain_roughness = 1; f.grain_size = 1; f.grain_size_unknown = 1;
    print("unknown_grain_size", &f);

    memset(&f, 0, sizeof f);
    f.dynamic_range = A; f.white_balance = A; f.red = A; f.blue = A; f.highlight = A; f.shadow = A;
    f.color = A; f.sharpness = A; f.noise_reduction = A;
    print("empty", &f);

    f.name = "My Look"; f.film = "MY FILM 400";
    print("film_only", &f);

    f.name = "Street"; f.film = "LEICA X"; f.dynamic_range = 1; f.white_balance = 0;
    print("spaced_film", &f);

    f.edited = 1;
    print("edited_recipe", &f);

    f.name = 0; f.edited = 1;
    print("edited_custom", &f);

    f.name = long_name; f.edited = 1; f.film = "Velvia"; f.dynamic_range = 2; f.white_balance = 1;
    f.red = 9; f.blue = -9; f.highlight = 2; f.shadow = -2; f.color = -2; f.sharpness = -2; f.noise_reduction = 2;
    f.grain_roughness = 2; f.grain_size = 1; f.chrome_effect = 2; f.chrome_blue = 2;
    f.halation_strength = 4; f.halation_color = 1; f.halation_size = 1; f.priority = 3;
    print("edited_long", &f);

    memset(&f, 0, sizeof f);
    f.name = long_name; f.film = "Velvia"; f.dynamic_range = 2; f.white_balance = 1;
    f.red = 9; f.blue = -9; f.highlight = 2; f.shadow = -2; f.color = -2; f.sharpness = -2; f.noise_reduction = 2;
    f.grain_roughness = 2; f.grain_size = 1; f.chrome_effect = 2; f.chrome_blue = 2;
    f.halation_strength = 4; f.halation_color = 1; f.halation_size = 1; f.priority = 3;
    print("long", &f);

    {
        static const struct { const char *label, *raw; unsigned int len; } parse_cases[] = {
#define P(label, lit) { label, lit, (unsigned int)(sizeof(lit) - 1) }
            P("parse_full", "ASCII\0\0\0FujiMod Recipe: Reggie's Portra | Classic Chrome | DR400 WB Auto"),
            P("parse_edited", "ASCII\0\0\0FujiMod Recipe: Street* | LEICA X | DR100 WB Auto"),
            P("parse_custom", "ASCII\0\0\0FujiMod Recipe: Custom | Provia | DR-Auto"),
            P("parse_film_only", "ASCII\0\0\0FujiMod Recipe: My Look | MY FILM 400"),
            P("parse_settings_only", "ASCII\0\0\0FujiMod Recipe: Custom | R+1 H-0.5"),
            P("parse_legacy", "FujiMod Recipe: Reggie's Portra | Classic Chrome DR400 WB Auto"),
            P("parse_blank", "\0\0\0\0\0\0\0\0        "),
            P("parse_other", "ASCII\0\0\0Some other camera note"),
#undef P
        };
        unsigned int i;
        for (i = 0; i < sizeof parse_cases / sizeof parse_cases[0]; ++i) {
            struct recipe_exif_parsed p;
            int ok = recipe_exif_parse((const unsigned char *)parse_cases[i].raw, parse_cases[i].len, &p);
            printf("%s %d %d %d %d [%s] [%s]\n", parse_cases[i].label, ok, p.is_custom, p.edited, p.has_film,
                   p.name, p.film);
        }
    }
    return 0;
}
