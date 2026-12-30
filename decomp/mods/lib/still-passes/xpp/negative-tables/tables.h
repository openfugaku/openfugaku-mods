#ifndef FM_STILL_XPP_NEGATIVE_TABLES_H
#define FM_STILL_XPP_NEGATIVE_TABLES_H

#include "fm_film_negative.h"
#include "x70mod.h"

/* A target header may place either table elsewhere (xt3-511.h, xt20-211.h: the data region); a target of located defines
 * says so with FM_NEGATIVE_CHROMA_IN_DATA_REGION and FM_NEGATIVE_LUT_IN_DATA_REGION. */
#ifdef FM_NEGATIVE_CHROMA_IN_DATA_REGION
#define FM_NEGATIVE_CHROMA_PLACEMENT(name) X70_DATA_REGION(name)
#endif
#ifdef FM_NEGATIVE_LUT_IN_DATA_REGION
#define FM_NEGATIVE_LUT_PLACEMENT(name) X70_DATA_REGION(name)
#endif
#ifndef FM_NEGATIVE_LUT_PLACEMENT
#define FM_NEGATIVE_LUT_PLACEMENT(name) X70_CODE_RODATA(name)
#endif
#ifndef FM_NEGATIVE_CHROMA_PLACEMENT
#define FM_NEGATIVE_CHROMA_PLACEMENT(name) X70_CODE_RODATA(name)
#endif

extern const struct FM_Negative_entry FM_Negative_lut[3][FM_NEGATIVE_LUT_SIZE]
    FM_NEGATIVE_LUT_PLACEMENT(FM_Negative_lut);
extern const struct FM_Negative_chroma FM_Negative_chroma
    FM_NEGATIVE_CHROMA_PLACEMENT(FM_Negative_chroma);

#endif
