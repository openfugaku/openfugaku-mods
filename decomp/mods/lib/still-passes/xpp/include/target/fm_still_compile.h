#ifndef FM_STILL_COMPILE_H
#define FM_STILL_COMPILE_H

/* The capture task has no NEON context: core registers only. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#endif
