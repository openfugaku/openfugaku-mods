/* Stock's IMAGE QUALITY on the selected body: target facts, by default the X-T20's. */
#ifndef XPP_QUALITY_KEYS_H
#define XPP_QUALITY_KEYS_H

#include "x70mod.h"

#ifndef XPP_SETP_QUALITY
#define XPP_SETP_QUALITY 0x1ca          /* UI_SETP_QUALITY */
#endif
#ifndef XPP_QUALITY_KEYS
#define XPP_QUALITY_KEYS 0, 1, 2, 3, 4  /* FINE, NORMAL, FINE+RAW, NORMAL+RAW, RAW */
#endif

/* The two keys an added quality stands on, {FINE, FINE+RAW}. */
#define XPP_QUALITY_LIKES_(fine, normal, fine_raw, normal_raw, raw) { fine, fine_raw }
#define XPP_QUALITY_LIKES__(keys) XPP_QUALITY_LIKES_(keys)
#define XPP_QUALITY_LIKES XPP_QUALITY_LIKES__(XPP_QUALITY_KEYS)

#endif
