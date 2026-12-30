#ifndef FM_FREESTANDING_STDINT_H
#define FM_FREESTANDING_STDINT_H

#include_next <stdint.h>

typedef __INTMAX_TYPE__ intmax_t;
typedef __UINTMAX_TYPE__ uintmax_t;

#ifndef INT8_MAX
#define INT8_MAX 127
#define INT8_MIN (-INT8_MAX - 1)
#endif
#ifndef UINT8_MAX
#define UINT8_MAX 255U
#endif
#ifndef INT16_MAX
#define INT16_MAX 32767
#define INT16_MIN (-INT16_MAX - 1)
#endif
#ifndef UINT16_MAX
#define UINT16_MAX 65535U
#endif
#ifndef INT32_MAX
#define INT32_MAX 2147483647
#define INT32_MIN (-INT32_MAX - 1)
#endif
#ifndef UINT32_MAX
#define UINT32_MAX 4294967295U
#endif

#endif
