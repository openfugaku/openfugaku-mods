/* lib/tone-effects' X-Processor Pro body (lib.json "xpp"): the shared source, unchanged, compiled with core registers
 * only. The pixel rows run on the still JPEG begin handler's task (lib/still-passes/xpp, tone-effects/xpp), whose VFP/NEON
 * context is unknown; the X-Processor Pro mod profile allows NEON (-mfpu=neon-vfpv4), which GCC 13's -O2 vectorizer
 * would otherwise use. Same integer arithmetic as the X70 build (no source line differs), so a plane comes out byte
 * for byte as the X70 library makes it.
 */
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing")      /* lib.json "flags" (XPP builds apply only the fixed list) */
/* No memset/memcpy calls for zeroing or copy loops: lib/libc is built with NEON allowed and its memset uses it. */
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#include "../tone_fx.c"
