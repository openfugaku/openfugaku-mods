/* Signed half-unit values, text and scale geometry. No firmware calls. */
#include "tone_curve.h"
static int clamp(int value)
{ return value<TONE_CURVE_MIN?TONE_CURVE_MIN:value>TONE_CURVE_MAX?TONE_CURVE_MAX:value; }
/* Stock index 0..4 runs +2 .. -2; fallback rounds toward zero. */
int tone_curve_value_from_index(int index)
{ index=clamp(2*(2-index));return index>TONE_CURVE_STOCK_MAX?TONE_CURVE_STOCK_MAX:index; }
int tone_curve_index_from_value(int value)
{ value=clamp(value);return value>TONE_CURVE_STOCK_MAX?0:2-value/2; }
int tone_curve_step(int value,int delta,int max)
{ value=clamp(value+delta);return value>max?max:value; }
static char *put(char *out,int value)
{
    value=clamp(value);
    if(value<0){*out++='-';value=-value;}else if(value>0)*out++='+';
    *out++='0'+value/2;
    if(value%2){*out++='.';*out++='5';}*out=0;
    return out;
}
void tone_curve_format(char *out,int value)
{ put(out,value); }
void tone_curve_row_value(char *out,int h,int s)
{ *out++='H';out=put(out,h);*out++=' ';*out++='S';put(out,s); }
int tone_curve_column_centre(unsigned int item)
{ return item?480:160; }
void tone_curve_scale(struct tone_curve_scale *scale,int x,int max)
{ scale->x=x;scale->top=TONE_CURVE_SCALE_TOP;scale->bottom=TONE_CURVE_SCALE_BOTTOM;scale->max=max; }
int tone_curve_tick_y(const struct tone_curve_scale *scale,int value)
{
    value=clamp(value);if(value>scale->max)value=scale->max;
    return scale->top+(scale->bottom-scale->top)*(scale->max-value)/(scale->max-TONE_CURVE_MIN);
}
