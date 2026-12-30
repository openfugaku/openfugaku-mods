#include <stdint.h>
#ifndef SIZE_MAX
#define SIZE_MAX __SIZE_MAX__
#endif
#ifndef INT16_MAX
#define INT16_MAX 32767
#endif
static long labs(long value){return value<0?-value:value;}
#ifdef XPP_TARGET
#include <stdlib.h>
/* The freestanding Cortex-A7 build does not import stock libc abs(). */
#define abs(value) __builtin_abs(value)
#endif
#include "../../../../repos/qr-code-generator/c/qrcodegen.c"
