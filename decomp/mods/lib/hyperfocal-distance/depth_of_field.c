#include "fm_depth_of_field.h"

/* f^2 / (N c) + f in micrometers. With f in tenths of a millimeter,
 * focal_um = focal_tenths * 100; N c = n100 * coc_um / 100 um. */
static unsigned long long hyperfocal_um(unsigned int focal_tenths, unsigned int n100,
                                        unsigned int coc_um)
{
    unsigned long long product = (unsigned long long)n100 * coc_um;
    unsigned long long focal_um = (unsigned long long)focal_tenths * 100u;

    if (!focal_tenths || focal_tenths >= 65535u || !n100 || n100 >= 65535u || !coc_um)
        return 0;
    return focal_um * focal_um * 100u / product + focal_um;
}

unsigned int FM_DepthOfField_hyperfocal(unsigned int focal_tenths, unsigned int n100, unsigned int coc_um)
{
    unsigned long long distance = (hyperfocal_um(focal_tenths, n100, coc_um) + 500u) / 1000u;
    return distance > 0xffffffffu ? 0u : (unsigned int)distance;
}

void FM_DepthOfField_limits(unsigned int focus_mm, unsigned int focal_tenths, unsigned int n100,
             unsigned int coc_um, struct FM_DepthOfField *field)
{
    unsigned long long h, s, f = (unsigned long long)focal_tenths * 100u, near_um, far_um;

    field->focus_mm = focus_mm;
    h = hyperfocal_um(focal_tenths, n100, coc_um);
    field->hyperfocal_mm = FM_DepthOfField_hyperfocal(focal_tenths, n100, coc_um);
    field->near_mm = field->far_mm = FM_DEPTH_OF_FIELD_INFINITE;
    if (!h || !field->hyperfocal_mm || focus_mm > FM_DEPTH_OF_FIELD_FAR_MM) {
        field->hyperfocal_mm = 0;
        return;
    }
    if (focus_mm == FM_DEPTH_OF_FIELD_INFINITE) {
        field->near_mm = (unsigned int)((h - f + 500u) / 1000u);
        return;
    }
    s = (unsigned long long)focus_mm * 1000u;
    if (s <= f)
        s = f + 1000u;
    /* Equivalent lens fractions with a bounded s*(s-f) numerator. Multiplying
     * s*(H-f) overflows at valid long-focal-length metadata even when H fits
     * the public millimeter result. Finite s is at most 100,000,000 um. */
    unsigned long long spread = s * (s - f), denominator = h + s - 2 * f;
    near_um = s - (spread + denominator - 1u) / denominator;
    field->near_mm = (unsigned int)((near_um + 500u) / 1000u);
    if (s >= h)
        return;
    far_um = s + spread / (h - s);
    field->far_mm = far_um >= (unsigned long long)FM_DEPTH_OF_FIELD_FAR_MM * 1000u ? FM_DEPTH_OF_FIELD_INFINITE
                 : (unsigned int)((far_um + 500u) / 1000u);
}
