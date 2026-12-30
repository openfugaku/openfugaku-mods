#ifndef FM_XT20_RAW_H
#define FM_XT20_RAW_H

/* What a RAW CONVERSION develops with, besides stock's own settings: the mod
 * settings (fm_raw_fields.h), the crop and output (crop.h, output.h) and the
 * effects. UI task, between conversions. */
#include "fm_raw_fields.h"

struct FM_RawEffects;    /* fm_raw_effects.h (lib/raw-develop/geometry) */

unsigned int FM_Xt20Raw_current(enum FM_RawField field);
void FM_Xt20Raw_apply(enum FM_RawField field, unsigned int value);
/* 1: the next conversion is a preview only and may run its passes at a reduced size. */
void FM_Xt20Raw_setDraft(int draft);
/* NULL clears. */
void FM_Xt20Raw_setEffects(const struct FM_RawEffects *effects);
/* The developed full-size plane's dimensions (width | height << 16) and serial. */
extern unsigned int FM_Xt20Raw_detailPlane, FM_Xt20Raw_detailSerial;

#endif
