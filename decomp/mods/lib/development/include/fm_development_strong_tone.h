#ifndef FM_DEVELOPMENT_STRONG_TONE_H
#define FM_DEVELOPMENT_STRONG_TONE_H

#include <stdbool.h>

/* Develop DR400 passes with HIGHLIGHT and SHADOW at -2 one step softer than
 * stock can, as the X100VI's D RANGE PRIORITY STRONG does. Other passes keep
 * stock's tables. An engine without the step keeps DR400 at -2/-2. */
void FM_Development_strongTone(bool on);

#endif
