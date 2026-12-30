#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The color pass's levels a picture was shot with: written in its MakerNote,
 * read back by its RAW CONVERSION, whose menu can change them for that
 * conversion alone. */
#include "../include/fm_still_queries.h"
#include "../include/xpp_still_color.h"
#include "../include/xpp_still_conversion.h"
#include "../include/xpp_still_request.h"
#include "x70_makernote.h"

/* The still metadata writer asks, once per picture (lib/xpp-still's session.c). */
unsigned int FM_Xt20Chrome_capture(void)
{
    return (unsigned int)FM_XppColorChosen.effect << FM_RAW_CHROME | (unsigned int)FM_XppColorChosen.blue << FM_RAW_BLUE;
}

static int recorded(const void *source, enum FM_RawField field)
{
    unsigned int values, level;
    if (!FM_Xt20Raw_captureMaker(source, &values))
        return -1;
    level = FM_Xt20Raw_field(values, field);
    return level ? (int)level * 32 : -1;
}
static int recorded_effect(const void *source) { return recorded(source, FM_RAW_CHROME); }
static int recorded_blue(const void *source) { return recorded(source, FM_RAW_BLUE); }

static struct x70_makernote_tag effect_tag = {
    .tag = 0x1048, .type = X70_MAKERNOTE_SHORT, .capture_value = recorded_effect,
};
static struct x70_makernote_tag blue_tag = {
    .tag = 0x104e, .type = X70_MAKERNOTE_SHORT, .capture_value = recorded_blue,
};
void FM_StillColorRecordTags(void)
{
    (void)x70_makernote_add(&effect_tag);
    (void)x70_makernote_add(&blue_tag);
}

bool FM_StillColorRecorded(const FM_StillShot *shot, int *effect, int *blue)
{
    unsigned int values;
    if (shot->origin == FM_STILL_RAW_CONVERSION) {
        *effect = (int)FM_XppStill_conversionValue(FM_RAW_CHROME);
        *blue = (int)FM_XppStill_conversionValue(FM_RAW_BLUE);
        return true;
    }
    if (!FM_Xt20Raw_captureRequest(FM_XppStill_recRequest(), &values))
        return false;
    *effect = (int)FM_Xt20Raw_field(values, FM_RAW_CHROME);
    *blue = (int)FM_Xt20Raw_field(values, FM_RAW_BLUE);
    return true;
}

void FM_StillColorConversion(int *effect, int *blue)
{
    *effect = (int)FM_Xt20Raw_current(FM_RAW_CHROME);
    *blue = (int)FM_Xt20Raw_current(FM_RAW_BLUE);
}

void FM_StillColorSetConversion(int effect, int blue)
{
    FM_Xt20Raw_apply(FM_RAW_CHROME, (unsigned int)effect);
    FM_Xt20Raw_apply(FM_RAW_BLUE, (unsigned int)blue);
}
