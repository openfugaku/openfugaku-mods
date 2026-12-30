#ifndef FM_CARDIO_COMPILE_H
#define FM_CARDIO_COMPILE_H

/* The steps run in stock's software-timer callbacks (every poller's tick) and on the media task: core
 * registers only, so that GCC emits no NEON. The timer stack's alignment and those tasks' VFP context
 * are not ours. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#endif
