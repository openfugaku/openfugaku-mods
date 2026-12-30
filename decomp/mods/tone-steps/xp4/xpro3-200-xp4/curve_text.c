/* tone-steps on the X-Pro3 2.00: the TONE CURVE value text with half steps.
 *
 * uilib_tone_curve_text(property) (0x35ad594, UILIB overlay) builds "H:<h> S:<s>" for the I.Q. TONE CURVE row
 * (property 0x3fa: HIGHLIGHT 0x3fc and SHADOW 0x3fe; 0x3fb is the movie pair 0x3fd / 0x3ff) into the 10-byte
 * buffer uilib_tone_curve_value (0x340abae). Each value comes from a seven-way jump table on the setting's key
 * (0x35ad3a8, 0x35ad49c: "+4" .. "-2"), so stock can only show whole steps. While a half step is current on
 * either axis the hook writes the string into its own buffer (a half step needs up to 13 characters) and
 * returns that; otherwise stock runs. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_menu_stock.h"
#include "../../xpp/tone_steps_xpp.h"
#include "../tone_steps_xp4.h"

enum { STILL_CURVE = 0x3fa };

char tone_steps_curve_text[16];

static char *put_half(char *p, int half)
{
    int whole = (half < 0 ? -half : half) / 2;
    if (half > 0) *p++ = '+';
    else if (half < 0) *p++ = '-';
    *p++ = (char)('0' + whole);
    if (half & 1) {
        *p++ = '.';
        *p++ = '5';
    }
    return p;
}

static int half_of(unsigned int axis)
{
    unsigned int setting = axis ? XP4_TONE_SHADOW_PROPERTY : XP4_TONE_HIGHLIGHT_PROPERTY;
    return tone_steps_current_of(tone_steps_xp4_word(axis), x70_settings_current_stock(setting));
}

int tone_steps_curve_text_hook(unsigned int *args)
{
    char *p = tone_steps_curve_text;
    if (args[0] != STILL_CURVE || (!tone_steps_xp4_word(0) && !tone_steps_xp4_word(1))) return 0;
    *p++ = 'H';
    *p++ = ':';
    p = put_half(p, half_of(0));
    *p++ = ' ';
    *p++ = 'S';
    *p++ = ':';
    p = put_half(p, half_of(1));
    *p = 0;
    args[0] = (unsigned int)tone_steps_curve_text;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_tone_curve_text, tone_steps_curve_text_hook);
