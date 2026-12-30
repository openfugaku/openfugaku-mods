#ifndef XPP_GLES_H
#define XPP_GLES_H

/* Initialize on the selected graphics owner before issuing GLES calls.
 * Initialization is serialized by that owner; successful bindings are then
 * immutable for this mod image's lifetime. No hooks or context are installed.
 * Returns zero only when every required export is present. */
int FM_gles_initialize(void);
int FM_gles_ready(void);
const char *FM_gles_missing_export(void);

/* Calls before successful initialization forward nothing and report
 * GL_INVALID_OPERATION through this error getter. */
unsigned int gles_get_current_error(void);
#define FM_GLES_VOID(symbol, exported, parameters, arguments) void symbol parameters;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) type symbol parameters;
#include "../calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN

#endif
