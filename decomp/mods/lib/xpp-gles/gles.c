/* Target-owned dispatch for existing shared GLES callers. */
#include "xpp_gles.h"
#include "api.h"

extern void *egl_get_proc_address(const char *name);

#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    typedef void (*FM_##symbol##_Call) parameters;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    typedef type (*FM_##symbol##_Call) parameters;
#include "calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN

struct FM_GlesDispatch {
    unsigned int (*error)(void);
#define FM_GLES_VOID(symbol, exported, parameters, arguments) FM_##symbol##_Call symbol;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) FM_##symbol##_Call symbol;
#include "calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
};
static struct FM_GlesDispatch FM_dispatch;
static unsigned int FM_loaded, FM_dispatchError;
static const char *FM_missing;
enum { FM_GL_INVALID_OPERATION = 0x502 };

int FM_gles_ready(void)
{
    return __atomic_load_n(&FM_loaded, __ATOMIC_ACQUIRE) != 0;
}

const char *FM_gles_missing_export(void) { return FM_missing; }

int FM_gles_initialize(void)
{
    struct FM_GlesDispatch next = {0};
    if (FM_gles_ready()) return 0;
    FM_missing = "glGetError";
    next.error = (unsigned int (*)(void))egl_get_proc_address(FM_missing);
    if (!next.error) goto missing;
#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    FM_missing = exported; \
    next.symbol = (FM_##symbol##_Call)egl_get_proc_address(exported); \
    if (!next.symbol) goto missing;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    FM_GLES_VOID(symbol, exported, parameters, arguments)
#include "calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
    FM_dispatch = next;
    FM_missing = 0;
    FM_dispatchError = 0;
    __atomic_store_n(&FM_loaded, 1, __ATOMIC_RELEASE);
    return 0;
missing:
    FM_dispatchError = FM_GL_INVALID_OPERATION;
    return -1;
}

unsigned int gles_get_current_error(void)
{
    unsigned int error = FM_dispatchError;
    FM_dispatchError = 0;
    if (error) return error;
    if (!FM_gles_ready()) return FM_GL_INVALID_OPERATION;
    return FM_dispatch.error();
}

#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    void symbol parameters \
    { \
        if (!FM_gles_ready()) { FM_dispatchError = FM_GL_INVALID_OPERATION; return; } \
        FM_dispatch.symbol arguments; \
    }
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    type symbol parameters \
    { \
        if (!FM_gles_ready()) { FM_dispatchError = FM_GL_INVALID_OPERATION; return fallback; } \
        return FM_dispatch.symbol arguments; \
    }
#include "calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
