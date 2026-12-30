/* X100VI highlight/shadow response on a 22-control gain table (0x31388f8): each
 * control moves linearly in the step between neighboring anchors, -2, 0, +2
 * and +4. ratio[0] and ratio[1] are the -2 and +2 anchors over neutral,
 * ratio[2] the +4 anchor over +2, ratio[3] the row's neutral over PROVIA's
 * (Q10). Controls below `split` follow SHADOW `s`, the rest HIGHLIGHT `h`,
 * both in half steps (-4..8). */
#include "include/fm_film_exr2.h"

/* out * (1 + (ratio/1024 - 1) * n/4), n half steps past the anchor below. */
static unsigned short scale(unsigned int out, unsigned int ratio, int n)
{
    int v = ((int)out * (4096 + ((int)ratio - 1024) * n) + 2048) >> 12;
    return v < 0 ? 0 : v > 0x1fff ? 0x1fff : (unsigned short)v;
}

/* From neutral controls. */
void film_hs_scale(unsigned short out[22], int h, int s, const unsigned short ratio[4][22], unsigned int split)
{
    unsigned int i;
    int t;
    for (i = 0; i != 22; ++i) {
        t = i < split ? s : h;
        if (t > 4) out[i] = scale(scale(out[i], ratio[1][i], 4), ratio[2][i], t - 4);
        else if (t) out[i] = scale(out[i], ratio[t > 0][i], t > 0 ? t : -t);
    }
}

/* From controls already at +2 on every axis past it. */
void film_hs_extend(unsigned short out[22], int h, int s, const unsigned short ratio[4][22], unsigned int split)
{
    unsigned int i;
    int t;
    for (i = 0; i != 22; ++i) {
        t = i < split ? s : h;
        if (t > 4) out[i] = scale(out[i], ratio[2][i], t - 4);
    }
}

/* PROVIA's neutral controls to the row's own at H/S 0 (x100vi-stage-audit 3a). */
void film_hs_base(unsigned short out[22], const unsigned short ratio[4][22])
{
    unsigned int i;
    for (i = 0; i != 22; ++i) out[i] = scale(out[i], ratio[3][i], 4);
}

/* D RANGE PRIORITY STRONG on a row's -2/-2 controls: the row's STRONG record (13-bit cap). */
void film_hs_strong_scale(unsigned short out[22], const unsigned short ratio[22])
{ unsigned int i; for (i = 0; i != 22; ++i) out[i] = scale(out[i], ratio[i], 4); }
