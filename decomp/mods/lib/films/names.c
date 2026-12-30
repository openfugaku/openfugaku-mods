#include "fm_film_names.h"

struct film_identity { int id; const char *name; };
static const struct film_identity identities[] = {
    {0,"Provia"}, {3,"Velvia"}, {1,"Astia"}, {13,"Classic Chrome"},
    {12,"Pro Neg. Hi"}, {11,"Pro Neg. Std"}, {7,"Monochrome STD"},
    {9,"Monochrome Yellow"}, {8,"Monochrome Red"}, {10,"Monochrome Green"},
    {5,"Sepia"}, {14,"Eterna"}, {15,"Classic Negative"},
    {16,"Eterna Bleach"}, {17,"Nostalgic Negative"}, {18,"Reala Ace"},
    {19,"Neutral"},
    {20,"Acros"}, {21,"Acros Yellow"}, {22,"Acros Red"}, {23,"Acros Green"},
    {24,"Warm Chrome"}
};
/* Other names for these films, accepted on input only: export writes the
 * canonical name above. Before 3c8ed4aef2 the X70 calibration of Classic
 * Negative was a separate film; it is now Classic Negative itself. ETERNA
 * BLEACH is also called Eterna Bleach Bypass, and ACROS' filters ACROS + Ye,
 * + R and + G. */
static const struct film_identity aliases[] = {
    {15,"Classic Negative X70"}, {16,"Eterna Bleach Bypass"}, {16,"Bleach Bypass"},
    {21,"ACROS + Ye"}, {22,"ACROS + R"}, {23,"ACROS + G"}
};

int FM_FilmNames_match(const char *left, const char *right, enum FM_FilmSpelling spelling)
{
    while (*left && *right) {
        unsigned int a = (unsigned char)*left++, b = (unsigned char)*right++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (spelling == FM_FilmSpelling_Name) {
            if (a == '-') a = ' ';
            if (b == '-') b = ' ';
        }
        if (a != b) return 0;
    }
    return *left == *right;
}

int FM_FilmNames_lookup(const char *name)
{
    unsigned int i;
    for (i=0; i<sizeof identities/sizeof identities[0]; ++i)
        if (FM_FilmNames_match(name, identities[i].name, FM_FilmSpelling_Name)) return identities[i].id;
    for (i=0; i<sizeof aliases/sizeof aliases[0]; ++i)
        if (FM_FilmNames_match(name, aliases[i].name, FM_FilmSpelling_Name)) return aliases[i].id;
    return -1;
}
const char *FM_FilmNames_name(int id)
{
    unsigned int i;
    for (i=0; i<sizeof identities/sizeof identities[0]; ++i)
        if (identities[i].id==id) return identities[i].name;
    return 0;
}

int FM_FilmNames_id(unsigned int index)
{
    return index < sizeof identities / sizeof identities[0] ? identities[index].id : -1;
}
