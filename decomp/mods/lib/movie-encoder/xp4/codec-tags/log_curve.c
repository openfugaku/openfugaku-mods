/* X-T30 II 2.04: F-Log2 transfer with the native F-Log exposure and colour pipeline. */
#include "x70mod.h"
#include "fm_hook.h"
#include "../../include/fm_movie_encoder.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

extern unsigned char live_profile[];
struct log_record {
    unsigned int id;
    unsigned char segments[10];
    unsigned short knots[31];
};
extern const struct log_record film_log_records[];

/* Fit F-Log2(F-Log^-1(stock(x))) on 4097 evenly spaced input samples.
 * Piecewise cubic Bezier, native widths 2^segment, shared endpoints;
 * least squares on interior controls with fixed black and white. Do not
 * stretch the last knot to full scale: these are the original highlights. */
static const unsigned short log2_knots[2][31] = {
    {1521, 2895, 3355, 3899, 4375, 4734, 5036, 5634, 6036, 6384, 7064,
     7505, 7880, 8608, 9079, 9465, 9860, 10145, 10415, 10673, 10901,
     11101, 11504, 11796, 12068, 12202, 12325, 12439, 12552, 12657, 12756},
    {1521, 2328, 2840, 3108, 3415, 3631, 3824, 4210, 4465, 4713, 5187,
     5527, 5835, 6439, 6882, 7279, 7673, 8010, 8317, 8624, 8900, 9157,
     9672, 10110, 10512, 10712, 10902, 11085, 11266, 11441, 11608},
};

/* Require an exact native curve in all three channels before writing.
 * Each packed array has one padding halfword between channels. */
static void remap(unsigned char *block)
{
    unsigned short *rgb = (unsigned short *)(block + 0x54);
    unsigned int variant = rgb[1] == film_log_records[0].knots[1] ? 0 : 1;
    const struct log_record *source = &film_log_records[variant];
    for (unsigned int i = 0; i < 10; ++i)
        if (block[0x4a+i] != source->segments[i]) return;
    for (unsigned int i = 0; i < 31; ++i)
        if (rgb[i] != source->knots[i] || rgb[32+i] != rgb[i] || rgb[64+i] != rgb[i]) return;

    for (unsigned int i = 0; i < 31; ++i)
        rgb[i] = rgb[32+i] = rgb[64+i] = log2_knots[variant][i];
}

FM_HOOK_ENTRY_ARGS(film_curve_pack, hevc_log_finalize);
int hevc_log_finalize(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    if (args[-1] != 0x2078a08 || profile == live_profile ||
        profile[0x4a] != 0x34 || profile[0x136] != 1 ||
        !FM_MovieEncoder_hevcLogActive()) return 0;
    typedef unsigned int pack_curve(unsigned int, unsigned int);
    args[0] = FM_ENTRY_ARGS_STOCK(hevc_log_finalize, pack_curve)(args[0], args[1]);
    remap((unsigned char *)args[1]);
    return 1;
}
