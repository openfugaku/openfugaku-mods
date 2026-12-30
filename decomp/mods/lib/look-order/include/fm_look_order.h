#ifndef FM_LOOK_ORDER_H
#define FM_LOOK_ORDER_H

/* The order in which a developed still gets its looks, on every camera: the
 * X100VI's pipeline (film, COLOR CHROME, smooth skin, grain, color space,
 * CLARITY), then the looks it does not have. One pass per order. A value is a
 * plain number: the build sorts by it. */
#define FM_LOOK_FILM_TOE 55u         /* the film's gain row, before its table */
#define FM_LOOK_FILM_TABLE 60u       /* the film's 3D table */
#define FM_LOOK_COLOR 100u           /* COLOR CHROME EFFECT, COLOR CHROME FX BLUE */
#define FM_LOOK_GRADE 110u           /* a color grade by table over the film */
#define FM_LOOK_TONE 120u            /* the tone effects: VIGNETTE, ROLLOFF, MONOCHROMATIC COLOR, SPLIT TONING */
#define FM_LOOK_SMOOTH 180u          /* SMOOTH SKIN EFFECT */
#define FM_LOOK_TEXTURE 200u         /* GRAIN EFFECT */
#define FM_LOOK_COLOR_SPACE 210u     /* working codes to sRGB */
#define FM_LOOK_LOCAL_CONTRAST 220u  /* CLARITY */
#define FM_LOOK_ISP_PROBE 221u       /* development only */
#define FM_LOOK_LIGHT 300u           /* HALATION */
#define FM_LOOK_LIGHT_FALLBACK 301u  /* HALATION where the full pass found no memory (XP5) */
#define FM_LOOK_DIFFUSION 350u       /* MIST FILTER */
#define FM_LOOK_LEAK 400u            /* LIGHT LEAKS */
#define FM_LOOK_BORDER 500u          /* FILM BORDERS and NEGATIVE */
#define FM_LOOK_STAMP 900u           /* DATE STAMP: on top of everything */
#define FM_LOOK_MATTE 950u           /* MATTE: around the finished photograph, its border and stamp included */
#define FM_LOOK_ORDERS 17u           /* the orders above */

#endif
