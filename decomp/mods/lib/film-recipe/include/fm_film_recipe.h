#ifndef FM_FILM_RECIPE_H
#define FM_FILM_RECIPE_H

/* The arithmetic that puts a film recipe into the values stock's film builders produce.
 * The caller reads the build's profile and owns every output; this library only computes. */

#define FM_FILM_MATRIX_VALUES 9
#define FM_FILM_CHROMA_VALUES 4
#define FM_FILM_LUMA_EDGES 4
#define FM_FILM_LUMA_BANDS 5

/* The percentage stock scales a matrix row by, from the profile's scale bytes: 0 unless mode
 * is 7 and on is set; then 800 .. 100 for steps 0..9, own for steps 10..12, else 100. */
unsigned int FM_film_matrix_scale_percent(unsigned int mode, unsigned int on, unsigned int step,
                                          unsigned int own);

/* Substitutes a film recipe's Q10 3x3 RGB matrix in row order. identity_row
 * replaces the first row with {0x400, 0, 0}. percent above 0 scales every
 * value by percent/100. values may alias recipe. */
void FM_film_matrix_substitute(short *values, const short *recipe, int identity_row,
                               unsigned int percent);

/* The chroma base row stock reads, from a recipe's chroma in store order (two diagonal,
 * then two cross terms): stock returns store entries 0, 2, 3, 1. */
void FM_film_chroma_base(long long *out, const short *chroma);

/* The luma bands: the enable byte, the edges, and one {correction, gain} halfword pair per
 * band. */
void FM_film_luma_bands(unsigned char *enable, unsigned char *edges, unsigned short *pairs,
                        unsigned int luma, const unsigned char *bounds, const short *corrections,
                        const unsigned short *gains);

/* Copies count tone curve knots. */
/* A grade applied over whatever film developed the picture, stock, added or LUT: output tone curves
 * (17 equal steps of the u14 range; RGB, then R, G, B) and a color matrix (Q12, rows sum to 4096,
 * so grays stay gray). */
enum { FM_FILM_GRADE_STEPS = 17, FM_FILM_GRADE_CURVES = 4, FM_FILM_GRADE_LEVELS = 65,
       FM_FILM_GRADE_BANDS = 6 };
struct FM_FilmGrade {
    unsigned short tone[FM_FILM_GRADE_CURVES][FM_FILM_GRADE_STEPS];
    short mix[9];                           /* the nearest a matrix comes to band: what the camera's matrix stage does */
    short unmix[9];                         /* its inverse, Q12 */
    /* The color mix itself, at the hues 0 30 60 120 225 300 degrees and in between: the chroma's own direction and
     * the one a quarter turn on, and what every channel gains per chroma, Q12. */
    short band[FM_FILM_GRADE_BANDS][3];
    short grade[3][FM_FILM_GRADE_LEVELS];    /* color grading: what R, G and B gain at 65 equal steps of luma, u14 */
    unsigned char curves;       /* bit per tone[] that is not the identity */
    unsigned char mixed;        /* 1: mix is not the identity */
    unsigned char graded;       /* 1: grade is not all 0 */
    unsigned char banded;       /* 1: mix falls visibly short of band, which needs a table */
    unsigned char developed;    /* 1: the picture has been through mix and the curves; FM_film_look_ycc does the rest */
};
struct FM_LookPlan {
    unsigned char isp_curves;   /* 1: apply look->tone in hardware ISP curve stages */
    unsigned char isp_mix;      /* 1: apply look->mix in hardware ISP 3x3 matrix stage */
    unsigned char table_look;   /* 1: apply full Layer 2 (FM_film_look_ycc) in post-ISP 3D LUT */
};

static inline int FM_film_look_isActive(const struct FM_FilmGrade *look)
{
    return look && (look->curves || look->mixed || look->graded);
}

struct FM_LookPlan FM_LookPipeline_plan(int base_film_has_lut, int user_lut_active,
                                        int body_has_rgb_curves, const struct FM_FilmGrade *look);

/* A grading hue is FM_LOOK_HUE_DEGREES from the one before, from red. */
enum { FM_LOOK_HUE_DEGREES = 3, FM_LOOK_HUES = 360 / FM_LOOK_HUE_DEGREES };

struct FM_FilmLookParams {
    signed char curve[4][5];        /* RGB, R, G, B x 5 zones (-30..+30) */
    signed char mix[6][3];          /* R, O, Y, G, B, M x (hue, sat, lum) (-15..+15) */
    signed char grade_hue[3];       /* shadows, midtones, highlights (0..FM_LOOK_HUES - 1) */
    signed char grade_strength[3];  /* 0..10 */
    signed char grade_light[3];     /* -10..+10 */
    signed char grade_balance;      /* -10..+10 */
};

int FM_film_look_params_isNeutral(const struct FM_FilmLookParams *p);
void FM_film_look_compile(const struct FM_FilmLookParams *p, struct FM_FilmGrade *out);
/* The parts of it an editor draws. The curve's output 0..1 at input u 0..1: */
float FM_film_look_curve(const signed char points[5], float u);
/* A grading hue as a full color, 0..1: */
void FM_film_look_hue(int hue, float rgb[3]);
/* How much of shadows, midtones and highlights a brightness 0..1 is; the three add up to 1: */
void FM_film_look_gradeWeights(const struct FM_FilmLookParams *p, float y, float weight[3]);
/* What the grading adds to R, G and B at a brightness 0..1: */
void FM_film_look_gradeGains(const struct FM_FilmLookParams *p, float y, float add[3]);

/* The look on one finished color, as a color map of lib/film-derive: Y, then Cb and Cr about neutral, in 1/256
 * code. FM_film_look_ycc is the whole look (the mix on linear light, the curves, the grading); FM_film_grade_ycc
 * what is left of it for a picture developed with mix and the curves: the bands' own part and the grading. */
/* The color mix on one color of linear light, any scale up to 28 bits. */
void FM_film_mix_bands(const struct FM_FilmGrade *look, const long long in[3], long long out[3]);
void FM_film_look_ycc(void *look, int ycc[3]);
void FM_film_grade_ycc(void *look, int ycc[3]);
void FM_film_tone_transfer(unsigned short *knots, unsigned int count, const unsigned short table[FM_FILM_GRADE_STEPS]);
void FM_film_matrix_mix(short matrix[9], const short mix[9]);
void FM_film_tone_knots(unsigned short *out, const unsigned short *knots, unsigned int count);

/* Scales each point of a built tone curve by moved / at, rounded to nearest; a point whose at
 * is 0 keeps its value. */
void FM_film_tone_rescale(unsigned short *out, const unsigned short *at, const unsigned short *moved,
                          unsigned int count);

#endif
