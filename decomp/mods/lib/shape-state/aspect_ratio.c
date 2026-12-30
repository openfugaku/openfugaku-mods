#include "fm_aspect_catalog.h"

int image_aspect_ratio_normalize(image_aspect_ratio_t *ratio)
{
    unsigned int width, height, remainder, divisor;
    if (!ratio || !ratio->width || !ratio->height) return 0;
    width = ratio->width; height = ratio->height;
    divisor = width;
    while (height) { remainder = divisor % height; divisor = height; height = remainder; }
    ratio->width /= divisor; ratio->height /= divisor;
    return 1;
}
int image_aspect_ratio_equal(image_aspect_ratio_t first, image_aspect_ratio_t second)
{
    return first.width && first.height && second.width && second.height &&
        (unsigned int)first.width * second.height == (unsigned int)second.width * first.height;
}
int shape_native_aspect(image_aspect_ratio_t ratio)
{
    if (image_aspect_ratio_equal(ratio, IMAGE_ASPECT_RATIO(16,9))) return 2;
    if (image_aspect_ratio_equal(ratio, IMAGE_ASPECT_RATIO(1,1))) return 3;
    return 1;
}
int shape_aspect_ratio_native(image_aspect_ratio_t ratio)
{
    return image_aspect_ratio_equal(ratio, IMAGE_ASPECT_RATIO(3,2)) ||
        image_aspect_ratio_equal(ratio, IMAGE_ASPECT_RATIO(16,9)) ||
        image_aspect_ratio_equal(ratio, IMAGE_ASPECT_RATIO(1,1));
}
int image_aspect_ratio_valid(image_aspect_ratio_t ratio)
{
    struct image_aspect_bounds bounds;
    /* Every accepted ratio must produce a nonempty encoder-aligned S crop.
     * Larger sizes use the same proportion with strictly larger bounds. */
    return image_aspect_bounds_for(ratio,2496,1664,16,8,&bounds) &&
        bounds.width >= 16 && bounds.height >= 8;
}
/* One side of a ratio: an integer, or a decimal with one or two places
 * ("2.35"). Returns the value in hundredths, or 0 when malformed. */
static unsigned int parse_side(const char **text)
{
    unsigned int value=0, digits=0, places=0;
    const char *cursor=*text;
    while (*cursor>='0' && *cursor<='9') {
        if (++digits>5) return 0;
        value=value*10+(unsigned int)(*cursor++-'0');
    }
    if (!digits) return 0;
    value*=100;
    if (*cursor=='.') {
        ++cursor;
        while (*cursor>='0' && *cursor<='9') {
            if (++places>2) return 0;
            value+=(unsigned int)(*cursor++-'0')*(places==1?10u:1u);
        }
        if (!places) return 0;
    }
    *text=cursor;
    return value;
}
int image_aspect_ratio_parse(const char *text, image_aspect_ratio_t *ratio)
{
    unsigned int width, height, divisor, remainder, a;
    image_aspect_ratio_t result;
    if (!text || !ratio) return 0;
    width=parse_side(&text);
    if (!width || *text++!=':') return 0;
    height=parse_side(&text);
    if (!height || *text) return 0;
    divisor=width; a=height;
    while (a) { remainder=divisor%a; divisor=a; a=remainder; }
    width/=divisor; height/=divisor;
    if (width>65535 || height>65535) return 0;
    result=IMAGE_ASPECT_RATIO(width,height);
    if (!image_aspect_ratio_valid(result)) return 0;
    *ratio=result; return 1;
}
static char *number(char *out, unsigned int value)
{
    char reverse[5]; unsigned int count=0;
    do { reverse[count++]=(char)('0'+value%10); value/=10; } while(value);
    while(count) *out++=reverse[--count];
    return out;
}
/* Proportions with a height of 20, 25, 50 or 100 are cinema ratios, written
 * in hundredths over one (47:20 is 2.35:1). Others are width:height. */
void image_aspect_ratio_format(image_aspect_ratio_t ratio, char *text)
{
    unsigned int hundredths;
    if (!text) return;
    if (!image_aspect_ratio_normalize(&ratio)) { *text=0; return; }
    if (ratio.height>=20 && 100%ratio.height==0) {
        hundredths=(unsigned int)ratio.width*(100/ratio.height);
        text=number(text,hundredths/100); *text++='.';
        *text++=(char)('0'+hundredths/10%10);
        if (hundredths%10) *text++=(char)('0'+hundredths%10);
        *text++=':'; *text++='1'; *text=0;
        return;
    }
    text=number(text,ratio.width); *text++=':';
    text=number(text,ratio.height); *text=0;
}
