/* The event ring. The record's core and task come from tasks, its raw tick
 * pair from timer-clock, and the exclusive attempt and publication from
 * critical-sections. One session block memory places holds the ring and the
 * active-scope slots. */
#ifdef FM_LOG_HOST
#ifndef FM_LOG_CAPACITY
#define FM_LOG_CAPACITY 960u
#endif
#else
#include "log_target.generated.h"
#define FM_LOG_CAPACITY LOG_LOG_RING_CAPACITY
#endif

#include "fm_log.h"
#include "fm_memory.h"
#include "fm_memory_plan.h"
#include "fm_tasks.h"
#include "x70_timer_clock.h"

struct FM_LogState *volatile FM_Log_state;
static volatile unsigned int log_initializing;

static unsigned int context_count(void)
{
    unsigned int cores = FM_Critical_coreCount();
    if (!cores || cores > FM_LOG_CORES) cores = FM_LOG_CORES;
    return cores * (FM_LOG_TASKS + 1);
}

static struct FM_LogRecord *records(struct FM_LogState *log)
{
    return (struct FM_LogRecord *)(log + 1);
}

static struct FM_LogScope *volatile *active_slots(struct FM_LogState *log)
{
    return (struct FM_LogScope *volatile *)(records(log) + log->capacity);
}

struct FM_LogRecord *FM_Log_record(struct FM_LogState *log, unsigned int index)
{
    return log && log->capacity ? records(log) + index % log->capacity : 0;
}

struct FM_LogScope *FM_Log_activeSlot(struct FM_LogState *log, unsigned int slot)
{
    return log && slot < context_count() ? active_slots(log)[slot] : 0;
}

static struct FM_LogState *state(void)
{
    struct FM_LogState *current = FM_Log_state;
    if (current) return current;
    /* The pointer is written once, before the other core's tasks run. A
     * second core that arrives early drops its records until it is visible. */
    if (__sync_lock_test_and_set(&log_initializing, 1u)) return 0;
    if (!FM_Log_state) {
        unsigned int bytes = (unsigned int)sizeof(struct FM_LogState) +
            FM_LOG_CAPACITY * (unsigned int)sizeof(struct FM_LogRecord) +
            context_count() * (unsigned int)sizeof(struct FM_LogScope *);
        /* Held from the first record to the end of the session. */
        FM_MEMORY_PLAN(ring, "log/ring", FM_PLAN_REQUIRED, FM_PLAN_ALL_PHASES, "", FM_PLAN_DEVICE,
                       sizeof(struct FM_LogState) + FM_LOG_CAPACITY * sizeof(struct FM_LogRecord) +
                           FM_LOG_CONTEXTS_MAX * sizeof(struct FM_LogScope *), 8, 1);
        struct FM_MemoryBlock block = FM_PLAN_RESERVE_SESSION(ring, bytes, FM_MEMORY_OTHER_CORE);
        if (block.address) {
            unsigned char *bytes_at = block.address;
            unsigned int i;
            for (i = 0; i < bytes; ++i) bytes_at[i] = 0;
            ((struct FM_LogState *)block.address)->capacity = FM_LOG_CAPACITY;
            FM_Critical_publish();
            FM_Log_state = block.address;
        }
    }
    __sync_lock_release(&log_initializing);
    return FM_Log_state;
}

unsigned int FM_Log_context(void)
{
    struct FM_TaskRunning running;
    unsigned int task;
    if (!FM_Tasks_current(&running)) return 0;
    task = running.native;
    if (task == FM_TASK_INTERRUPT) task = 255u;
    else if (task >= 255u) task = 0;
    return ((running.core & 255u) << 8) | task;
}

static unsigned int context_slot(unsigned int context)
{
    unsigned int task = context & 255u, core = (context >> 8) % context_count();
    return core * (FM_LOG_TASKS + 1) + (task < FM_LOG_TASKS ? task : FM_LOG_TASKS);
}

const struct FM_LogCapabilities *FM_Log_capabilities(void)
{
    static struct FM_LogCapabilities capabilities;
    capabilities.capacity = FM_LOG_CAPACITY;
    capabilities.contexts = context_count();
    capabilities.text_bytes = 48;
    return &capabilities;
}

unsigned int FM_Log_write(unsigned int event, unsigned int subject,
    unsigned int a, unsigned int b, unsigned int callback, unsigned int invocation)
{
    struct FM_LogState *log = state();
    struct FM_LogRecord *record;
    struct timer_clock_sample sample;
    FM_CriticalToken token;
    unsigned int sequence, context;
    if (!log || !event || event >= Log_EventCount ||
        !FM_Critical_tryLock(&log->lock, &token)) return 0;
    sequence = log->next_sequence + 1;
    /* Sequence zero means a dropped entry. A wrap starts a fresh era. */
    if (!sequence) { sequence = 1; log->count = 0; }
    record = records(log) + (sequence - 1) % FM_LOG_CAPACITY;
    context = FM_Log_context();
    record->event = event; record->context = context;
    record->subject = subject; record->argument0 = a; record->argument1 = b;
    record->callback = callback; record->invocation = invocation;
    (void)x70_timer_clock_read(&sample);
    record->ticks = sample.raw.tick;
    record->timer_offset = sample.raw.reload >= sample.raw.count ?
        sample.raw.reload - sample.raw.count : 0;
    record->sequence = sequence;
    log->next_sequence = sequence;
    if (log->count < FM_LOG_CAPACITY) ++log->count;
    FM_Critical_unlock(&log->lock, token);
    return sequence;
}

void FM_Log_scopeEnter(struct FM_LogScope *scope, unsigned int owner,
    unsigned int callback, unsigned int kind, unsigned int input, int history)
{
    struct FM_LogState *log = state();
    unsigned int slot = 0;
    scope->context = FM_Log_context();
    if (log) slot = context_slot(scope->context);
    scope->previous = log ? active_slots(log)[slot] : 0; scope->owner = owner;
    scope->callback = callback; scope->kind = kind; scope->input = input;
    scope->invocation = history ? FM_Log_write(
        kind == Callback_Init ? Init_Enter : kind == Callback_Applied ? SettingsCallback_Enter : MenuCallback_Enter,
        owner, kind, input, callback, 0) : 0;
    FM_Critical_publish();
    if (log) active_slots(log)[slot] = scope;
    FM_Critical_publish();
}

void FM_Log_scopeLeave(struct FM_LogScope *scope, unsigned int result, int history)
{
    struct FM_LogState *log = state();
    if (history) FM_Log_write(
        scope->kind == Callback_Init ? Init_Exit : scope->kind == Callback_Applied ? SettingsCallback_Exit : MenuCallback_Exit,
        scope->owner, scope->kind, result, scope->callback, scope->invocation);
    if (log) active_slots(log)[context_slot(scope->context)] = scope->previous;
    FM_Critical_publish();
}

int FM_Log_copy(unsigned int after, unsigned int cutoff, struct FM_LogRecord *out, unsigned int capacity)
{
    struct FM_LogState *log = state();
    FM_CriticalToken token;
    unsigned int first, last, sequence, count = 0;
    if (!log || !out || !capacity) return 0;
    if (capacity > 16) capacity = 16;
    if (!FM_Critical_tryLock(&log->lock, &token)) return -1;
    last = log->next_sequence;
    first = last - log->count + 1;
    if (last > cutoff) last = cutoff;
    if (first <= after) first = after + 1;
    if (after != ~0u) for (sequence = first; sequence <= last && count < capacity; ++sequence) {
        out[count++] = records(log)[(sequence - 1) % log->capacity];
        if (sequence == ~0u) break;
    }
    FM_Critical_unlock(&log->lock, token);
    return (int)count;
}

/* Appends text bytes up to capacity, stopping at the terminating NUL. */
static unsigned int append_text(unsigned char *out, unsigned int length, unsigned int capacity, const char *text)
{
    for (; text && *text && length < capacity; ++text) out[length++] = (unsigned char)*text;
    return length;
}

/* Writes bytes as 12-byte parts, one record each (at least one, zero padded).
 * Record: subject, argument0 = byte offset | header, then the part in the three words after it. */
static void write_parts(unsigned int event, unsigned int subject, unsigned int header,
    const unsigned char *bytes, unsigned int length)
{
    unsigned int offset = 0, i, words[3];
    unsigned char *part = (unsigned char *)words;
    do {
        for (i = 0; i < 12; ++i) part[i] = offset + i < length ? bytes[offset + i] : 0;
        FM_Log_write(event, subject, offset | header, words[0], words[1], words[2]);
        offset += 12;
    } while (offset < length);
}

void FM_Log_path(unsigned int invocation, const char *folder, const char *name)
{
    unsigned char path[72];
    unsigned int length;
    if (!invocation) return;
    length = append_text(path, 0, sizeof path, folder);
    if (name && *name) {
        if (length < sizeof path) path[length++] = '\\';
        length = append_text(path, length, sizeof path, name);
    }
    if (length < sizeof path) path[length++] = 0;
    write_parts(FilePath_Part, invocation, 0, path, length);
}

/* Text line parts: the value is the subject. argument0 also carries the line length and a
 * 16-bit line tag, the sequence number the line starts at, so each part names its line
 * even when siblings are dropped. */
void FM_Log_text(const char *text, unsigned int value)
{
    struct FM_LogState *log = state();
    unsigned char line[48];
    unsigned int length = append_text(line, 0, sizeof line, text);
    unsigned int tag = ((log ? log->next_sequence : 0) + 1) & 0xffff;
    write_parts(Log_Text, value, (length << 8) | (tag << 16), line, length);
}

/* Optional diagnostic consumer; it must obey the recorder's nonblocking rules.
 * A weak definition also links on hosts without ELF undefined-weak semantics. */
__attribute__((weak, noinline))
void FM_Log_observeInit(FM_LogInitObserver function, unsigned int stage, int entering)
{
    (void)function; (void)stage; (void)entering;
}

void FM_Log_runInit(void (*function)(void), unsigned int stage)
{
    FM_Log_observeInit(function, stage, 1);
    FM_LOG_VOID(function, function, Callback_Init, stage, 1, function());
    FM_Log_observeInit(function, stage, 0);
}
