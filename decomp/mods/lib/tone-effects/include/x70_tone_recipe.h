#ifndef X70_TONE_RECIPE_H
#define X70_TONE_RECIPE_H
/* A recipe's tone effects (VIGNETTE, HIGHLIGHT ROLLOFF, MONOCHROMATIC COLOR,
 * SPLIT TONING) in one word, provided by the tone-effects mod. The recipes
 * mod references these weakly: without the owner it refuses recipes whose
 * word is not X70_TONE_RECIPE_OFF.
 *
 * Bits: vignette 0-1, rolloff 2-3, WC + 9 4-8, MG + 9 9-13, shadow 14-15,
 * shadow hue 16-18, highlight 19-20, highlight hue 21-23, balance + 2 24-26
 * (x70_tone_fx.h ranges). */
#include "x70_tone_fx.h"

#define X70_TONE_DEFAULT_SHADOW_HUE 4      /* CYAN */
#define X70_TONE_DEFAULT_HIGHLIGHT_HUE 1   /* ORANGE */

static inline unsigned int x70_tone_pack(const struct x70_tone_settings *s)
{
    return (unsigned int)s->vignette | (unsigned int)s->rolloff << 2 | (unsigned int)(s->wc + 9) << 4 |
           (unsigned int)(s->mg + 9) << 9 | (unsigned int)s->shadow << 14 | (unsigned int)s->shadow_hue << 16 |
           (unsigned int)s->highlight << 19 | (unsigned int)s->highlight_hue << 21 |
           (unsigned int)(s->balance + 2) << 24;
}

static inline void x70_tone_unpack(unsigned int w, struct x70_tone_settings *s)
{
    s->vignette = (int)(w & 3u);
    s->rolloff = (int)(w >> 2 & 3u);
    s->wc = (int)(w >> 4 & 31u) - 9;
    s->mg = (int)(w >> 9 & 31u) - 9;
    s->shadow = (int)(w >> 14 & 3u);
    s->shadow_hue = (int)(w >> 16 & 7u);
    s->highlight = (int)(w >> 19 & 3u);
    s->highlight_hue = (int)(w >> 21 & 7u);
    s->balance = (int)(w >> 24 & 7u) - 2;
}

/* Everything OFF, WC and MG 0, BALANCE 0, the default hues. */
#define X70_TONE_RECIPE_OFF (9u << 4 | 9u << 9 | (unsigned int)X70_TONE_DEFAULT_SHADOW_HUE << 16 | \
                             (unsigned int)X70_TONE_DEFAULT_HIGHLIGHT_HUE << 21 | 2u << 24)

/* The current settings as a recipe word; 1. */
int x70_tone_recipe_current(unsigned int *word);
/* Applies a recipe word (ignored when out of range). persist saves the
 * settings section; previews pass 0. */
void x70_tone_recipe_apply(unsigned int word, int persist);
/* 1 when the word is in range (no owner needed). */
static inline int x70_tone_recipe_valid(unsigned int w)
{
    struct x70_tone_settings s;
    if (w >> 27)
        return 0;
    x70_tone_unpack(w, &s);
    return s.vignette < X70_TONE_VIGNETTE_GRADES && s.rolloff < X70_TONE_ROLLOFF_GRADES && s.wc <= X70_TONE_MONO_MAX &&
           s.mg <= X70_TONE_MONO_MAX && s.shadow < X70_TONE_STRENGTHS && s.highlight < X70_TONE_STRENGTHS &&
           s.balance <= X70_TONE_BALANCE_MAX;
}

#endif
