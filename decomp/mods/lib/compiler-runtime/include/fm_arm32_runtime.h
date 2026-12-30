#ifndef FM_ARM32_RUNTIME_H
#define FM_ARM32_RUNTIME_H

/* Division-by-zero callbacks defined by the ARM Run-time ABI. */
int __aeabi_idiv0(int proposed);
long long __aeabi_ldiv0(long long proposed);

#endif
