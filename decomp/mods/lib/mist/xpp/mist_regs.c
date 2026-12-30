/* lib/mist's X-Processor Pro body (lib.json "xpp"): the shared sources, unchanged, compiled with core registers
 * only. MIST FILTER runs on the still JPEG begin handler's task (lib/still-passes/xpp/diffusion), whose
 * VFP/NEON context is unknown; the X-Processor Pro mod profile allows NEON (-mfpu=neon-vfpv4), which GCC 13's -O2
 * vectorizer would otherwise use. Same integer arithmetic as the X70 build (no source line differs).
 */
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing")      /* lib.json "flags" (XPP builds apply only the fixed list) */
/* No memset/memcpy calls for zeroing or copy loops: lib/libc is built with NEON allowed and its memset uses it. */
#pragma GCC optimize("no-tree-loop-distribute-patterns")
/* On ARM mist.c's compositing loop is mist_pairs.S; clip8_q7 serves only its C model (the XPP build is -Werror). */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../mist.c"
#include "../setting.c"
