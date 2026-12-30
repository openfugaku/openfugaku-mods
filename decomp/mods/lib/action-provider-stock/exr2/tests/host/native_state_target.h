#ifndef TEST_NATIVE_STATE_TARGET_H
#define TEST_NATIVE_STATE_TARGET_H

#include <stdint.h>

extern volatile unsigned char stock_fn_operation;
#define FUJIMOD_NATIVE_FN_OPERATION_ADDRESS ((uintptr_t)&stock_fn_operation)

#endif
