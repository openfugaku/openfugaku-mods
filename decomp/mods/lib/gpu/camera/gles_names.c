/* The shared renderer's GLES calls, bound by name (fm_gles.h). */
#include "../include/fm_gles.h"

#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    typedef void (*FM_Gles_##symbol) parameters;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    typedef type (*FM_Gles_##symbol) parameters;
#include "../include/fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN

struct FM_GlesCalls {
    unsigned int (*error)(void);
#define FM_GLES_VOID(symbol, exported, parameters, arguments) FM_Gles_##symbol symbol;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) FM_Gles_##symbol symbol;
#include "../include/fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
};

enum { FM_GLES_INVALID_OPERATION = 0x502 };

static struct FM_GlesCalls calls;
static struct FM_GlesTrace trace;
static int bound;
static unsigned int pending_error;
static const char *missing;

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static void *find(const struct FM_GlesName *names, int count, const char *name)
{
    int i;
    for (i = 0; i < count; ++i)
        if (names[i].name && same(names[i].name, name)) return names[i].routine;
    return 0;
}

int FM_Gles_bind(const struct FM_GlesName *names, int count)
{
    struct FM_GlesCalls next;
    missing = "glGetError";
    next.error = (unsigned int (*)(void))find(names, count, missing);
    if (!next.error) goto absent;
#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    missing = exported; \
    next.symbol = (FM_Gles_##symbol)find(names, count, exported); \
    if (!next.symbol) goto absent;
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    FM_GLES_VOID(symbol, exported, parameters, arguments)
#include "../include/fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
    calls = next;
    missing = 0;
    pending_error = 0;
    bound = 1;
    return 0;
absent:
    bound = 0;
    pending_error = FM_GLES_INVALID_OPERATION;
    return -1;
}

int FM_Gles_ready(void) { return bound; }

const char *FM_Gles_missing(void) { return missing; }

void FM_Gles_setTrace(const struct FM_GlesTrace *observer)
{
    if (observer) trace = *observer;
    else trace.before = 0, trace.after = 0;
}

unsigned int gles_get_current_error(void)
{
    unsigned int error = pending_error;
    pending_error = 0;
    if (error) return error;
    if (!bound) return FM_GLES_INVALID_OPERATION;
    return calls.error();
}

#define FM_GLES_VOID(symbol, exported, parameters, arguments) \
    void FM_GlesCall_##symbol parameters \
    { \
        if (!bound) { pending_error = FM_GLES_INVALID_OPERATION; return; } \
        if (trace.before) trace.before(exported); \
        calls.symbol arguments; \
        if (trace.after) trace.after(); \
    }
#define FM_GLES_RETURN(type, symbol, exported, parameters, arguments, fallback) \
    type FM_GlesCall_##symbol parameters \
    { \
        type result; \
        if (!bound) { pending_error = FM_GLES_INVALID_OPERATION; return fallback; } \
        if (trace.before) trace.before(exported); \
        result = calls.symbol arguments; \
        if (trace.after) trace.after(); \
        return result; \
    }
#include "../include/fm_gles_calls.inc"
#undef FM_GLES_VOID
#undef FM_GLES_RETURN
