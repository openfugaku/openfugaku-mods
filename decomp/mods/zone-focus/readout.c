/* The readout's text and the bar's scale. */
#include "readout.h"

unsigned int zone_enlarged_coc_um(unsigned int coc_um, unsigned int before, unsigned int after)
{
    unsigned int value = after ? (coc_um * before + after / 2u) / after : coc_um;

    return value ? value : 1u;
}

int zone_at_hyperfocal(const struct FM_DepthOfField *zone)
{
    unsigned long long h = zone->hyperfocal_mm, s = zone->focus_mm;

    if (!h || !s)
        return 0;
    return s * 100u >= h * 94u && s * 100u <= h * 106u;
}

static char *put_text(char *p, const char *text)
{
    while (*text)
        *p++ = *text++;
    return p;
}

static char *put_number(char *p, unsigned int value, unsigned int digits)
{
    char buffer[10];
    unsigned int count = 0;

    do {
        buffer[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value || count < digits);
    while (count)
        *p++ = buffer[--count];
    return p;
}

unsigned int zone_format_distance(char *out, unsigned int mm, int feet)
{
    char *p = out;
    unsigned int value;

    if (mm == FM_DEPTH_OF_FIELD_INFINITE) {
        *p++ = '~';
    } else if (feet) {
        value = (unsigned int)(((unsigned long long)mm * 100u + 1524u) / 3048u);   /* tenths of a foot */
        if (value < 100u) {
            p = put_number(p, value / 10u, 1);
            *p++ = '.';
            p = put_number(p, value % 10u, 1);
        } else if ((value + 5u) / 10u >= 330u) {
            *p++ = '~';
            *p = 0;
            return 1;
        } else {
            p = put_number(p, (value + 5u) / 10u, 1);
        }
        p = put_text(p, "ft");
    } else {
        value = ((unsigned long long)mm + 5u) / 10u;                                                  /* centimeters */
        if (value < 100u) {
            *p++ = '0';
            *p++ = '.';
            p = put_number(p, value, 2);
        } else if (((unsigned long long)mm + 50u) / 100u < 100u) {
            value = ((unsigned long long)mm + 50u) / 100u;
            p = put_number(p, value / 10u, 1);
            *p++ = '.';
            p = put_number(p, value % 10u, 1);
        } else if (((unsigned long long)mm + 500u) / 1000u < 100u) {
            p = put_number(p, ((unsigned long long)mm + 500u) / 1000u, 1);
        } else {
            *p++ = '~';
            *p = 0;
            return 1;
        }
        *p++ = 'm';
    }
    *p = 0;
    return (unsigned int)(p - out);
}

unsigned int zone_format_readout(char *out, const struct FM_DepthOfField *zone, int feet)
{
    char *p = out;

    if (zone->focus_mm == FM_DEPTH_OF_FIELD_INFINITE) {
        p = put_text(p, "~ HYPERFOCAL ");
        p += zone_format_distance(p, zone->hyperfocal_mm, feet);
        *p = 0;
        return (unsigned int)(p - out);
    }
    if (zone_at_hyperfocal(zone))
        p = put_text(p, "H ");
    p += zone_format_distance(p, zone->focus_mm, feet);
    p = put_text(p, " > ");
    p += zone_format_distance(p, zone->near_mm, feet);
    p = put_text(p, " - ");
    p += zone_format_distance(p, zone->far_mm, feet);
    *p = 0;
    return (unsigned int)(p - out);
}

/* log2 in 1/256 steps, linear within each octave (a few percent off the true
 * logarithm, which a bar scale does not show). */
static unsigned int log2_q8(unsigned int value)
{
    unsigned int octave = 0;

    while (value >= 2u << octave)
        octave++;
    return (octave << 8) + (unsigned int)(((unsigned long long)(value - (1u << octave)) << 8) >> octave);
}

unsigned int zone_scale_x(unsigned int mm, unsigned int width)
{
    unsigned int span = log2_q8(ZONE_SCALE_FAR_MM * 16u / ZONE_SCALE_NEAR_MM) - log2_q8(16u);
    unsigned int position;

    if (mm == FM_DEPTH_OF_FIELD_INFINITE || mm >= ZONE_SCALE_FAR_MM)
        return width;
    if (mm <= ZONE_SCALE_NEAR_MM)
        return 0;
    position = log2_q8(mm * 16u / ZONE_SCALE_NEAR_MM) - log2_q8(16u);
    return (unsigned int)((unsigned long long)position * width / span);
}
