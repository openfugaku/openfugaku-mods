#ifndef XPP_RAW_CONVERSION_PASSES_H
#define XPP_RAW_CONVERSION_PASSES_H

/* The passes over a developed plane (a stock plane descriptor) before stock
 * resizes it to `out`: 1 when a preview ran on a draft that was scaled back
 * into it. */
int FM_Xt20Raw_convertPasses(void *source, const void *out, unsigned int job, unsigned int preview);

#endif
