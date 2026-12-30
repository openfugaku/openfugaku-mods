#ifndef FM_XPP_STILL_CONVERSION_H
#define FM_XPP_STILL_CONVERSION_H

struct FM_RawEffects;    /* fm_raw_effects.h (lib/raw-develop/geometry) */

#include "../../include/fm_raw_fields.h"

/* A still record's capture kind (+0x418) that stock develops as an ordinary still. Stock's RAW
 * develop parameter setup groups 0x21..0x24 and 2..4 as one family (0x165bc28: kind - 0x21 <= 3 or
 * kind - 2 <= 2; 0x24 alone sets the parameter at +0x2ae to 1). An emulator REC shot is 0x21; a
 * camera RAF shot at DYNAMIC RANGE 200 % or 400 % converts as 0x24 (camera BUG REPORTs, 2026-11-29). Only a body
 * with in-camera RAW conversion names the kind (XPP_CAPTURE_KIND_NORMAL); the others include this header for the
 * declarations below. */
#ifdef XPP_CAPTURE_KIND_NORMAL
static inline int FM_Xt20Raw_stillKind(unsigned int kind)
{
    return kind - XPP_CAPTURE_KIND_NORMAL <= 3u || kind - 2u <= 2u;
}
#endif
unsigned int FM_Xt20Raw_current(enum FM_RawField field);
void FM_Xt20Raw_apply(enum FM_RawField field, unsigned int value);
unsigned int FM_Xt20Raw_takeConversion(void);
/* 1: the next RAW conversion is a preview only and may run its passes at a reduced size. */
void FM_Xt20Raw_setDraft(int draft);
unsigned int FM_Xt20Raw_pendingTone(enum FM_RawField field);
int FM_Xt20Raw_captureMaker(const void *source, unsigned int *values);
int FM_Xt20Raw_captureRequest(const void *request, unsigned int *values);
unsigned int FM_XppStill_conversionValue(enum FM_RawField field);

/* UI task; NULL clears. Call it only between conversions. */
void FM_Xt20Raw_setEffects(const struct FM_RawEffects *effects);
/* The request while in PLAY, else NULL. Weak: absent without the RAW conversion library. */
const struct FM_RawEffects *FM_Xt20Raw_effects(void) __attribute__((weak));
static inline const struct FM_RawEffects *FM_RawEffects_conversion(int converting_raw)
{
    return converting_raw && FM_Xt20Raw_effects ? FM_Xt20Raw_effects() : 0;
}
/* Full-size developed detail plane dimensions (w | h<<16) and serial (raw_conversion.c). */
extern unsigned int FM_Xt20Raw_detailPlane, FM_Xt20Raw_detailSerial;

/* The target adapter supplies the owned, packed RAW converter buffer. */
void FM_XppStill_runConversion(unsigned int source, unsigned int width, unsigned int height, unsigned int job);
/* Whether a conversion with these values runs any pass. */
int FM_XppStill_conversionWanted(unsigned int job);
int FM_Xt20Raw_monochrome(void);
#endif
