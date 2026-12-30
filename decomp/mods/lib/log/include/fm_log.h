#ifndef FM_LOG_H
#define FM_LOG_H

#include "fm_critical_sections.h"

/* A bounded ring of event records and short texts. A write is one exclusive
 * attempt: a busy ring drops the record and returns zero, with no retry,
 * allocation, formatting, file I/O or scheduling. */
enum FM_LogEvent {
    Log_Invalid,
#define LOG_EVENT(name, description) name,
#include "events.def"
#undef LOG_EVENT
    Log_EventCount
};
enum FM_LogCallback {
    Callback_Invalid,
#define LOG_CALLBACK(name) Callback_##name,
#include "callbacks.def"
#undef LOG_CALLBACK
    Callback_Count
};

/* The ring's record count is a body fact: the target header names it. A host
 * build or a body without the field uses the full ring. */
#ifndef FM_LOG_CAPACITY
#define FM_LOG_CAPACITY 960u
#endif
#ifndef FM_LOG_CORES
#define FM_LOG_CORES 4u          /* the most any body has; contexts is runtime */
#endif
enum { FM_LOG_TASKS = 121, FM_LOG_CONTEXTS_MAX = FM_LOG_CORES * (FM_LOG_TASKS + 1) };

struct FM_LogRecord {
    unsigned int sequence, ticks, timer_offset, event, context;
    unsigned int subject, argument0, argument1, callback, invocation;
};                                              /* 40 bytes, little-endian */
typedef char FM_LogRecord_size[sizeof(struct FM_LogRecord) == 40 ? 1 : -1];

struct FM_LogCapabilities {
    unsigned int capacity;      /* records in the ring */
    unsigned int contexts;      /* core x task slots */
    unsigned int text_bytes;    /* longest text part */
};
const struct FM_LogCapabilities *FM_Log_capabilities(void);

/* Where the caller runs: core in bits 8..15 and, in bits 0..7, the kernel's
 * number of the running task (stock's tasks and the mods' alike), 255 in an
 * interrupt handler, 0 when the tasks service cannot name the task or its
 * number does not fit. */
unsigned int FM_Log_context(void);

/* One attempt. 1 recorded, 0 dropped (busy, uninitialized or interrupted). */
unsigned int FM_Log_write(unsigned int event, unsigned int subject,
                          unsigned int argument0, unsigned int argument1,
                          unsigned int callback, unsigned int invocation);
/* At most 16 records under one nonblocking attempt. -1 contention, else
 * copied. after/cutoff are sequence numbers valid within one 32-bit era. */
int FM_Log_copy(unsigned int after, unsigned int cutoff,
                struct FM_LogRecord *out, unsigned int capacity);
/* Copies at most 48 bytes of text (up to NUL) as Log_Text parts with value as
 * subject. One attempt per part; a contended part is dropped. */
void FM_Log_text(const char *utf8, unsigned int value);

/* Stack-local; restored on every normal return. history false updates only
 * the active-callback diagnostics and never the ring. */
struct FM_LogScope {
    struct FM_LogScope *previous;
    unsigned int owner, callback, kind, input, context, invocation;
};
void FM_Log_scopeEnter(struct FM_LogScope *scope, unsigned int owner,
                       unsigned int callback, unsigned int kind,
                       unsigned int input, int history);
void FM_Log_scopeLeave(struct FM_LogScope *scope, unsigned int result,
                       int history);

/* A path is folder, separator when name is nonempty, then name; cut at 72
 * bytes, with a NUL in its final part when shorter. */
void FM_Log_path(unsigned int invocation, const char *folder, const char *name);
/* The framework's early and late init entries. */
void FM_Log_runInit(void (*function)(void), unsigned int stage);

/* A bounded observer of the framework's early and late init entries. No OS
 * or file calls: early init precedes services. The default is empty. */
typedef void (*FM_LogInitObserver)(void);
void FM_Log_observeInit(FM_LogInitObserver function, unsigned int stage,
                        int entering);

/* The diagnostic ABI: the ring's records and the scope slots. The state is a
 * session block the interface asks memory for; this pointer names it so a host
 * tool can read the block. sequence zero means a dropped entry; context is
 * FM_Log_context's. The records
 * and the active slots follow this header in the block, so a reader uses the
 * accessors rather than a capacity-dependent offset. */
struct FM_LogState {
    FM_CriticalLock lock;
    unsigned int next_sequence, count, capacity;
};
extern struct FM_LogState *volatile FM_Log_state;
struct FM_LogRecord *FM_Log_record(struct FM_LogState *state, unsigned int index);
struct FM_LogScope *FM_Log_activeSlot(struct FM_LogState *state, unsigned int slot);

#define FM_LOG_PTR(p) ((unsigned int)(__UINTPTR_TYPE__)(p))
#define FM_LOG_TEXT(text, value) FM_Log_text(text, (unsigned int)(value))
#define FM_LOG(event, owner, a, b) FM_Log_write(event, FM_LOG_PTR(owner), (unsigned int)(a), (unsigned int)(b), 0, 0)
#define FM_LOG_CALL(owner, fn, kind, input, history, expression) ({ \
    struct FM_LogScope fm_log_scope; \
    FM_Log_scopeEnter(&fm_log_scope, FM_LOG_PTR(owner), FM_LOG_PTR(fn), kind, (unsigned int)(input), history); \
    __typeof__(expression) fm_log_result = (expression); \
    FM_Log_scopeLeave(&fm_log_scope, 0, history); \
    fm_log_result; \
})
/* Canvas navigation returns an action struct, not an integer status. */
#define FM_LOG_ACTION(owner, fn, callback_kind, input, history, expression) ({ \
    struct FM_LogScope fm_log_scope; \
    FM_Log_scopeEnter(&fm_log_scope, FM_LOG_PTR(owner), FM_LOG_PTR(fn), callback_kind, (unsigned int)(input), history); \
    __typeof__(expression) fm_log_result = (expression); \
    FM_Log_scopeLeave(&fm_log_scope, (unsigned int)fm_log_result.kind, history); \
    fm_log_result; \
})
#define FM_LOG_INT(owner, fn, kind, input, history, expression) ({ \
    struct FM_LogScope fm_log_scope; \
    FM_Log_scopeEnter(&fm_log_scope, FM_LOG_PTR(owner), FM_LOG_PTR(fn), kind, (unsigned int)(input), history); \
    int fm_log_result = (expression); \
    FM_Log_scopeLeave(&fm_log_scope, (unsigned int)fm_log_result, history); \
    fm_log_result; \
})
#define FM_LOG_VOID(owner, fn, kind, input, history, expression) do { \
    struct FM_LogScope fm_log_scope; \
    FM_Log_scopeEnter(&fm_log_scope, FM_LOG_PTR(owner), FM_LOG_PTR(fn), kind, (unsigned int)(input), history); \
    expression; \
    FM_Log_scopeLeave(&fm_log_scope, 0, history); \
} while (0)

#endif
