#ifndef FM_FILM_RECIPE_DATA_H
#define FM_FILM_RECIPE_DATA_H

/* A film as its file and the editor describe it. The units are the EXR II film
 * stage's; another generation converts them (provisional, README.md). */
struct film_recipe {
    short matrix[9];
    short chroma[4];
    unsigned char bounds[4];
    short corrections[5];
    unsigned short gains[5];
    unsigned char segments[9];
    /* The film whose brightness gain table this film uses: native value + 1;
     * 0 keeps PROVIA's, FM_FILM_GAIN_UNITY none; from FM_FILM_GAIN_ROW on,
     * PROVIA's neutral table with the X100VI highlight/shadow row n. */
    unsigned char gain_source;
    unsigned short points[28];
};
typedef char film_recipe_layout[sizeof(struct film_recipe) == 116 &&
                                __builtin_offsetof(struct film_recipe, gain_source) == 59 ? 1 : -1];

#define FM_FILM_GAIN_UNITY 0xffu
#define FM_FILM_GAIN_ROW 0xf0u

#endif
