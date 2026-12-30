/* lib/films/picker/xpro3-200-xp4 looks (looks.c, FILM-LOOKS.md): one record per added film, read by this library and by recipes/xpp
 * (the film defaults of a hand pick or a load). Values in recipe units: WB the Fujifilm remote code (2 AUTO, 4
 * DAYLIGHT, 0x8007 Kelvin) and Kelvin the temperature; grain 1 OFF, 2 WEAK, 3 STRONG; chrome 0 OFF, 1 WEAK, 2 STRONG. */
#ifndef FILM_XE4_LOOK_H
#define FILM_XE4_LOOK_H

struct xe4_film_look {
    unsigned char key;                  /* the film's choice key; 0 ends the table */
    /* Baked: the hint text's amounts (whole steps) */
    signed char shift_r, shift_b, color, highlight;
    /* PENDING on the X-E4 (FILM-LOOKS.md values, not applied here): clarity steps, rolloff 0 OFF / 1 WEAK,
     * halation 0 OFF / 2 MEDIUM RED */
    signed char clarity;
    unsigned char rolloff, halation;
    /* Defaults */
    unsigned short wb, kelvin;          /* kelvin 0: no Kelvin */
    unsigned char grain, grain_large;   /* grain_large 0 SMALL */
    unsigned char chrome, chrome_blue;
};

/* looks.c (weak for recipes: absent without the films lane): the look of an added film's key, or 0. */
const struct xe4_film_look *film_xe4_look(unsigned int key);

#endif
