/* Host builds of the EXR II stage runners: their interrupt masks and barriers run only on the ARM. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define __asm__
#define volatile(...)
