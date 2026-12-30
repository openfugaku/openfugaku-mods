/* TONE CURVE (x100f-212): stock keys, values and texts. No firmware calls.
 * Values are in units of 1/unit step: unit 1 whole steps (stock), unit 2 half steps (with tone-steps, or
 * stock's own half-step keys on the X-S10).
 */
#include "tone_curve_xpp.h"

static int clamp_units(int value, int unit)
{
    return value < TONE_CURVE_MIN * unit ? TONE_CURVE_MIN * unit : value > TONE_CURVE_MAX * unit ? TONE_CURVE_MAX * unit : value;
}
static int clamp(int value) { return clamp_units(value, 1); }
int tone_curve_value_of_key(unsigned int key)
{
    return key <= (unsigned int)(TONE_CURVE_MAX - TONE_CURVE_MIN) ? TONE_CURVE_KEY_ZERO - (int)key : 0;
}
int tone_curve_key_of_value(int value) { return TONE_CURVE_KEY_ZERO - clamp(value); }
int tone_curve_half_of_key(unsigned int key)
{
    return key <= (unsigned int)((TONE_CURVE_MAX - TONE_CURVE_MIN) * 2) ? TONE_CURVE_MAX * 2 - (int)key : 0;
}
unsigned int tone_curve_key_of_half(int half) { return (unsigned int)(TONE_CURVE_MAX * 2 - clamp_units(half, 2)); }
int tone_curve_step_units(int value, int delta, int unit)
{
    int next = value + delta;
    if ((delta > 0 && next > XPP_TONE_CURVE_MAX * unit) || (delta < 0 && next < XPP_TONE_CURVE_MIN * unit))
        return clamp_units(value, unit);
    return clamp_units(next, unit);
}
int tone_curve_step(int value, int delta) { return tone_curve_step_units(value, delta, 1); }

static char *put(char *out, const char *text)
{
    while (*text) *out++ = *text++;
    return out;
}
static char *number(char *out, int value, int unit)
{
    value = clamp_units(value, unit);
    if (value < 0) *out++ = '-', value = -value;
    else if (value > 0) *out++ = '+';
    *out++ = (char)('0' + value / unit);
    if (value % unit) out = put(out, ".5");
    return out;
}
void tone_curve_summary_text_units(char *out, int highlight, int shadow, int unit)
{
    out = put(out, "H");
    out = number(out, highlight, unit);
    out = put(out, " S");
    out = number(out, shadow, unit);
    *out = 0;
}
void tone_curve_summary_text(char *out, int highlight, int shadow) { tone_curve_summary_text_units(out, highlight, shadow, 1); }
void tone_curve_popup_text_units(char *out, unsigned int item, int value, int locked, int unit)
{
    /* 15 characters at most: "HIGHLIGHT <+1.5>" drops its space */
    out = put(out, item ? "SHADOW " : !locked && unit > 1 && value % unit ? "HIGHLIGHT" : "HIGHLIGHT ");
    if (!locked) *out++ = '<';
    out = number(out, value, unit);
    if (!locked) *out++ = '>';
    *out = 0;
}
void tone_curve_popup_text(char *out, unsigned int item, int value, int locked)
{
    tone_curve_popup_text_units(out, item, value, locked, 1);
}

/* The full screen's geometry (XPP_TONE_CURVE_SCREEN). */
int tone_curve_scale_x(int canvas_width, int x70_x) { return x70_x * canvas_width / 640; }
int tone_curve_scale_y(int canvas_height, int x70_y) { return x70_y * canvas_height / 480; }
int tone_curve_column_centre(unsigned int item) { return item ? 480 : 160; }
int tone_curve_tick_y_units(int value, int unit)
{
    if (value < XPP_TONE_CURVE_MIN * unit) value = XPP_TONE_CURVE_MIN * unit;
    if (value > XPP_TONE_CURVE_MAX * unit) value = XPP_TONE_CURVE_MAX * unit;
    return TONE_CURVE_SCALE_TOP + (TONE_CURVE_SCALE_BOTTOM - TONE_CURVE_SCALE_TOP) * (XPP_TONE_CURVE_MAX * unit - value) /
        ((XPP_TONE_CURVE_MAX - XPP_TONE_CURVE_MIN) * unit);
}
int tone_curve_tick_y(int value) { return tone_curve_tick_y_units(value, 1); }
void tone_curve_value_text_units(char *out, int value, int unit)
{
    out = number(out, value, unit);
    *out = 0;
}
void tone_curve_value_text(char *out, int value) { tone_curve_value_text_units(out, value, 1); }
