#ifndef FM_GLES_H
#define FM_GLES_H

/* The OpenGL ES 1.1 calls of the shared renderer (fm_gles_calls.inc), for a
 * body whose firmware lists its graphics routines by name. The caller, a
 * platform part that knows where that list is, binds them once; after that
 * each gles_* function below forwards to the firmware routine of its name.
 * No context is made here, and no hook: the calls draw into whatever
 * context the caller has made current, on the task that owns it. */

#include <stdint.h>

/* One row of a firmware name table: the exported name and its routine. */
struct FM_GlesName {
    const char *name;
    void *routine;
};

/* Find every call of fm_gles_calls.inc, and glGetError, among `count` rows.
 * Returns 0 when all are there; otherwise -1, nothing is bound, and
 * FM_Gles_missing names the first one absent. Binding again replaces the
 * routines. Not safe against a call running at the same time: bind on the
 * task that draws. */
int FM_Gles_bind(const struct FM_GlesName *names, int count);
int FM_Gles_ready(void);
/* The first name the last failed FM_Gles_bind did not find; 0 otherwise. */
const char *FM_Gles_missing(void);

/* Optional observer of every forwarded call, for a probe or a watchdog that
 * must name a call that did not return: `before` runs with the exported
 * name just before the firmware routine, `after` right after it returns.
 * Either may be 0. Neither may issue a gles_* call (glGetError goes around
 * them through gles_get_current_error). */
struct FM_GlesTrace {
    void (*before)(const char *exported);
    void (*after)(void);
};
void FM_Gles_setTrace(const struct FM_GlesTrace *trace);

/* Calls before a successful bind forward nothing and report
 * GL_INVALID_OPERATION here once. */
unsigned int gles_get_current_error(void);
/* Each call is a routine named FM_GlesCall_<name>, reached through an inline
 * function of the renderer's name. The image so defines no symbol of the
 * renderer's names: a firmware ledger may give some of them (gles_scissor,
 * gles_draw_arrays) to routines inside the driver, which these are not. */
#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    void FM_GlesCall_##symbol parameters; \
    static inline void symbol parameters { FM_GlesCall_##symbol arguments; }
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    type FM_GlesCall_##symbol parameters; \
    static inline type symbol parameters { return FM_GlesCall_##symbol arguments; }
#include "fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN

#endif
