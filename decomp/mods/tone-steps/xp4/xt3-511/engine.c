/* tone-steps on the X-T3 5.11: the half-step blend (README.md, static analysis of the X-T3 5.11 image).
 *
 * highlight_shadow_curve_build (profile, enable, u16 out[40]) reaches highlight_shadow_curve_merge(family, shadow
 * slider, highlight slider, class, out) on its normal path once, with profile +0x54 (SHADOW) and +0x53 (HIGHLIGHT);
 * the merge fetches each slider's 40-point curve and takes the shadow curve below the family's split index and the
 * highlight curve from it up. The X-T20 graph is the same with 22 points (tone-steps/xpp). A half step is the average
 * of stock's merge at the value it stands on and at the other neighbor, as the XPP port does. Scene/filter variants
 * (the merge call in 0x1d74818) and every other caller stay stock.
 *
 * Off (no half step current): the merge hook returns at its first test. */
#include "x70mod.h"
#include "fm_hook.h"
#include "../../xpp/tone_steps_xpp.h"
#include "../tone_steps_xp4.h"

#define CURVE_POINTS 40

/* Return address of highlight_shadow_curve_build's normal-path merge call. */
extern char hs_build_merge_return[];

typedef void merge_fn(unsigned int, unsigned int, unsigned int, unsigned int, unsigned short *);

/* highlight_shadow_curve_merge(family, shadow, highlight, cls, out[40]): any task (the still
 * and live builds); pure apart from out. */
int tone_xt3_merge_hook(unsigned int *args);
FM_HOOK_ENTRY_ARGS(highlight_shadow_curve_merge, tone_xt3_merge_hook);
int tone_xt3_merge_hook(unsigned int *args)
{
    unsigned int family, shadow, highlight, cls, other_s, other_h;
    unsigned short *out, other[CURVE_POINTS];
    int h, s;
    ++tone_steps_xt3.calls;
    if (!tone_steps_xt3.enabled[0] && !tone_steps_xt3.enabled[1]) return 0;      /* off: stock */
    if (args[-1] != (unsigned int)hs_build_merge_return) return 0;
    h = tone_steps_xp4_word(0), s = tone_steps_xp4_word(1);
    if (!h && !s) return 0;
    family = args[0], shadow = args[1], highlight = args[2], cls = args[3];
    out = (unsigned short *)args[4];
    other_h = highlight, other_s = shadow;
    if (h && (unsigned int)tone_steps_word_under(h) == highlight) other_h = (unsigned int)tone_steps_word_other(h);
    if (s && (unsigned int)tone_steps_word_under(s) == shadow) other_s = (unsigned int)tone_steps_word_other(s);
    if (other_h == highlight && other_s == shadow) { ++tone_steps_xt3.stale; return 0; }   /* not this setting */
    FM_ENTRY_ARGS_STOCK(tone_xt3_merge_hook, merge_fn)(family, shadow, highlight, cls, out);
    FM_ENTRY_ARGS_STOCK(tone_xt3_merge_hook, merge_fn)(family, other_s, other_h, cls, other);
    tone_steps_blend(out, other, CURVE_POINTS);
    tone_steps_xt3.last_family = (int)family, tone_steps_xt3.last_shadow = (int)shadow;
    tone_steps_xt3.last_highlight = (int)highlight, tone_steps_xt3.last_cls = (int)cls;
    ++tone_steps_xt3.blends;
    return 1;
}
