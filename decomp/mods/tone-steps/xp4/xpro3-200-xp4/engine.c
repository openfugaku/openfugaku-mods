/* tone-steps on the X-Pro3 2.00: the half-step blend.
 *
 * The X-Pro3's tone shape (tone_shape_merge_caller 0x1f22a3c, target symbol evidence tone_shape_merge) builds one
 * 40-point curve per slider from whole-step codes (2..8 for -2..+4, 4 = 0): tone_shape_band_code(family, code) ->
 * tone_shape_class_code(band, context byte 1) -> tone_shape_curve_load(code, context byte 3, curve). It then calls
 * tone_shape_merge(shadow curve, highlight curve, split, out) once, at 0x1f22be8, which takes the shadow curve below
 * the split and the highlight curve from it up. That call is redirected here. For an axis with a half step current,
 * its curve is averaged with the curve of the whole step on the half step's other side (one code up for a positive
 * half step, one down for a negative one), built through the same three stock calls, and stock's merge runs on the
 * result, as the X-T3 and XPP ports average two whole-step merges.
 *
 * The neighbor is taken from the code the build used, so film-sims' LEICA X HIGHLIGHT -1 (its slider redirect at
 * 0x1f22b70) moves both steps down together. The family, the two codes and the context are the caller's locals at
 * fixed places around the shadow curve (r11-0xb8): family r11-0xc0, shadow r11-0xbf, highlight r11-0xbe, context
 * r11-0x18. A preset's sliders (context byte 2 set) stay stock.
 *
 * Off (no half step current): the redirect calls stock's merge at once. */
#include "x70mod.h"
#include "../../xpp/tone_steps_xpp.h"
#include "../tone_steps_xp4.h"

#define CURVE_POINTS 40
#define CODE_LOWEST 2           /* -2 */
#define CODE_HIGHEST 8          /* +4 */
enum {
    MERGE_CALL = 0x1ac,         /* 0x1f22be8: bl tone_shape_merge */
    FRAME_FAMILY = -8,          /* from the shadow curve (r11-0xb8): r11-0xc0 */
    FRAME_SHADOW = -7,          /* r11-0xbf */
    FRAME_HIGHLIGHT = -6,       /* r11-0xbe */
    FRAME_CONTEXT = 0xa0,       /* r11-0x18 */
    CONTEXT_CLASS = 1, CONTEXT_PRESET = 2, CONTEXT_CURVE = 3,
};

extern char tone_shape_merge_caller[];
extern void tone_shape_merge(const unsigned short *shadow, const unsigned short *highlight, unsigned int split,
                             unsigned short *out);
extern void tone_shape_band_code(unsigned int family, unsigned int code, unsigned char *band);
extern void tone_shape_class_code(unsigned int band, unsigned int cls, unsigned char *code);
extern void tone_shape_curve_load(unsigned int code, unsigned int kind, unsigned short *curve);

/* The other whole step of an axis's half step, as a code next to the one the build used; 0 for none. */
static unsigned int other_code(int word, unsigned int code)
{
    unsigned int other;
    if (!word) return 0;
    other = tone_steps_word_half(word) > 0 ? code + 1 : code - 1;
    return other >= CODE_LOWEST && other <= CODE_HIGHEST ? other : 0;
}

static void blend_with(unsigned short *curve, unsigned int family, unsigned int code, const unsigned char *context)
{
    unsigned short other[CURVE_POINTS];
    unsigned char band, cls;
    tone_shape_band_code(family, code, &band);
    tone_shape_class_code(band, context[CONTEXT_CLASS], &cls);
    tone_shape_curve_load(cls, context[CONTEXT_CURVE], other);
    tone_steps_blend(curve, other, CURVE_POINTS);
}

static void tone_xpro3_merge(unsigned short *shadow, unsigned short *highlight, unsigned int split,
                             unsigned short *out)
{
    const unsigned char *frame = (const unsigned char *)shadow;
    const unsigned char *context = frame + FRAME_CONTEXT;
    unsigned int family, other_s, other_h;
    ++tone_steps_xt3.calls;
    if ((tone_steps_xt3.enabled[0] || tone_steps_xt3.enabled[1]) && !context[CONTEXT_PRESET]) {
        family = frame[FRAME_FAMILY];
        other_h = other_code(tone_steps_xp4_word(0), frame[FRAME_HIGHLIGHT]);
        other_s = other_code(tone_steps_xp4_word(1), frame[FRAME_SHADOW]);
        if (other_h) blend_with(highlight, family, other_h, context);
        if (other_s) blend_with(shadow, family, other_s, context);
        if (other_h || other_s) {
            tone_steps_xt3.last_family = (int)family, tone_steps_xt3.last_shadow = frame[FRAME_SHADOW];
            tone_steps_xt3.last_highlight = frame[FRAME_HIGHLIGHT], tone_steps_xt3.last_cls = (int)split;
            ++tone_steps_xt3.blends;
        }
    }
    tone_shape_merge(shadow, highlight, split, out);
}
FM_HOOK_BL((unsigned int)tone_shape_merge_caller + MERGE_CALL, tone_xpro3_merge);
