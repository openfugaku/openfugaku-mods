#ifndef FM_STILL_CLARITY_CAPTURE_H
#define FM_STILL_CLARITY_CAPTURE_H

#include "fm_still_clarity.h"

#if defined(FM_XT20_STOCK_MENU) && defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
#define FM_CLARITY_SPLIT_SETTING 1

/* X-T20 capture and RAW CONVERSION handling belongs to the still provider. */
int FM_ClarityNativeValue(int current, int raw);
int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw);
int FM_ClarityRawCurrent(void);
void FM_ClarityRawApply(int value, int persist);
extern volatile int clarity_raw;

#define FM_CLARITY_CAPTURE()

#elif defined(XPP_TARGET) && !defined(XP4_TARGET)
#define FM_CLARITY_SPLIT_SETTING 1

int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw);

static int FM_ClarityNativeValue(int current, int raw)
{
    (void)raw;
    return current;
}

#define FM_CLARITY_CAPTURE()

#elif defined(XP4_TARGET)
#define FM_CLARITY_SPLIT_SETTING 0

static int FM_ClarityNativeValue(int current, int raw)
{
    (void)raw;
    return current;
}

static int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw)
{
    (void)origin;
    (void)raw;
    return current;
}

#define FM_CLARITY_CAPTURE()

#else
#define FM_CLARITY_SPLIT_SETTING 0

#include "fm_features.h"
#include <target/fm_picture_metadata_port.h>

static int FM_ClarityNativeValue(int current, int raw)
{
    return FM_FEATURE_HIDDEN() ? 0 : FM_StillClarityExifValue(current, raw);
}

static int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw)
{
    return origin == FM_STILL_RAW_CONVERSION ? raw : current;
}

#if !FM_PICTURE_METADATA_NATIVE
#include "fm_raw_conversion.h"
#include "x70_makernote.h"

#define FM_CLARITY_CAPTURE() \
    static unsigned int shot_clarity(void) \
    { return Clarity_encodeLevel(FM_ClarityNativeValue(FM_ClarityValue(), clarity_raw)); } \
    X70_SHARED static struct x70_makernote_tag maker_tag = {0, CLARITY_TAG, X70_MAKERNOTE_SHORT, shot_clarity}; \
    static int parsed_clarity = -1; \
    static void read_clarity(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result) \
    { \
        (void)tiff; \
        (void)parser; \
        parsed_clarity = -1; \
        if (result < 2) return; \
        unsigned int count = (unsigned int)directory[0] | (unsigned int)directory[1] << 8; \
        if (count > ((unsigned int)result - 2) / 12 || count > 512) return; \
        unsigned int index; \
        for (index = 0; index < count; ++index) { \
            const unsigned char *entry = directory + 2 + index * 12; \
            if (((unsigned int)entry[0] | (unsigned int)entry[1] << 8) == CLARITY_TAG && \
                ((unsigned int)entry[2] | (unsigned int)entry[3] << 8) == X70_MAKERNOTE_SHORT) { \
                parsed_clarity = (int)((unsigned int)entry[8] | (unsigned int)entry[9] << 8); \
                return; \
            } \
        } \
    } \
    X70_SHARED static struct x70_makernote_reader maker_reader = {0, read_clarity}; \
    static void clarity_register_tag(void) \
    { \
        (void)x70_makernote_add(&maker_tag); \
        (void)x70_makernote_read(&maker_reader); \
    } \
    FM_ON(FM_BootSettings, clarity_register_tag); \
    static void clarity_conversion_open(const struct FM_RawConversionOpened *event) \
    { \
        (void)event; \
        Clarity_restoreLevel((unsigned int)parsed_clarity, parsed_clarity >= 0); \
    } \
    FM_ON(FM_RawConversionOpened, clarity_conversion_open)
#endif
#endif

#endif
