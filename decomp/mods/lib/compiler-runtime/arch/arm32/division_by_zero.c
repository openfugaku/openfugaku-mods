#include "fm_arm32_runtime.h"
/* The linked arithmetic archive also uses freestanding memory operations. */
#include <string.h>

/* Mod division-by-zero policy for the freestanding ARM runtime.
 * https://github.com/ARM-software/abi-aa/blob/main/rtabi32/rtabi32.rst
 * Helpers propose zero or the signed/unsigned saturation value. Preserve it.
 */
__attribute__((weak)) int __aeabi_idiv0(int proposed)
{
    return proposed;
}

__attribute__((weak)) long long __aeabi_ldiv0(long long proposed)
{
    return proposed;
}
