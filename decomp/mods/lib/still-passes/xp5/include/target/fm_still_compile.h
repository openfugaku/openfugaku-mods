#ifndef FM_STILL_COMPILE_H
#define FM_STILL_COMPILE_H

/* The provider compiles every caller with -mgeneral-regs-only; so must the chain. */
#pragma GCC target("general-regs-only")

#endif
