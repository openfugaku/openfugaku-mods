#include <assert.h>
#include <limits.h>

#include "fm_arm32_runtime.h"

int main(void)
{
    assert(__aeabi_idiv0(0) == 0);
    assert(__aeabi_idiv0(INT_MIN) == INT_MIN);
    assert(__aeabi_idiv0(INT_MAX) == INT_MAX);
    assert(__aeabi_ldiv0(0) == 0);
    assert(__aeabi_ldiv0(LLONG_MIN) == LLONG_MIN);
    assert(__aeabi_ldiv0(LLONG_MAX) == LLONG_MAX);
}
