#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "fm_log.h"
extern _Thread_local unsigned int log_test_context, log_test_native, log_test_tick;
extern _Thread_local unsigned int log_test_attempts, log_test_refuse;
extern unsigned int log_test_core_count;
static unsigned int accepted[2];
static void *writer(void *argument)
{
    unsigned int core = (unsigned int)(unsigned long)argument, i;
    log_test_context = (core << 8) | 1;
    for (i = 0; i < 30000; ++i) {
        log_test_tick = i;
        if (FM_Log_write(MenuCallback_Enter, core, i, ~i, 42, 0)) ++accepted[core];
    }
    return 0;
}
/* Text lines through the production writer, then the ring is dumped to dump for decode tests.
 * The third line drops its middle part; the decoder must show that gap, not fill it. */
static void check_text(FILE *dump)
{
    static const char exact[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKL";
    static const char dropped[] = "AAAAAAAAAAAABBBBBBBBBBBBCCCCCC";
    struct FM_LogRecord out[16];
    unsigned int n, after = 0, i;
    assert(strlen(exact) == 48);
    FM_Log_state = 0;
    FM_Log_text("ok", 7);
    FM_Log_text(exact, 8);
    FM_Log_text("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ", 9);
    log_test_attempts = 0; log_test_refuse = 2;
    FM_Log_text(dropped, 10);
    log_test_refuse = 0;
    assert(FM_Log_state->count == 1 + 4 + 4 + 2);
    assert(FM_Log_record(FM_Log_state, 0)->event == Log_Text && FM_Log_record(FM_Log_state, 0)->subject == 7);
    assert(FM_Log_record(FM_Log_state, 0)->argument0 == ((2u << 8) | (1u << 16)));
    assert(FM_Log_record(FM_Log_state, 1)->argument0 == ((48u << 8) | (2u << 16)));
    assert(FM_Log_record(FM_Log_state, 9)->subject == 10);
    assert(FM_Log_record(FM_Log_state, 9)->argument0 == ((30u << 8) | (10u << 16)));
    assert(FM_Log_record(FM_Log_state, 10)->subject == 10);
    assert(FM_Log_record(FM_Log_state, 10)->argument0 == ((30u << 8) | (10u << 16) | 24));
    while ((n = (unsigned int)FM_Log_copy(after, ~0u, out, 16))) {
        for (i = 0; i < n; ++i) assert(fwrite(&out[i], sizeof out[i], 1, dump) == 1);
        after = out[n - 1].sequence;
    }
    assert(!fflush(dump));
}

int main(int argc, char **argv)
{
    struct FM_LogRecord out[16];
    struct FM_LogScope outer, inner;
    pthread_t threads[2]; unsigned int i, n, cutoff;
    FILE *dump;
    log_test_context = 1;
    assert(argc == 2 && (dump = fopen(argv[1], "wb")));
    assert(FM_Log_copy(0, ~0u, out, 16) == 0);
    FM_Log_state->lock.word = 1;
    assert(!FM_Log_write(MenuCallback_Enter, 1, 2, 3, 4, 5));
    assert(FM_Log_copy(0, ~0u, out, 16) == -1);
    FM_Log_scopeEnter(&outer, 1, 2, Callback_Draw, 0, 0);
    assert(FM_Log_activeSlot(FM_Log_state, 1) == &outer);
    FM_Log_scopeEnter(&inner, 3, 4, Callback_Query, 0, 0);
    assert(FM_Log_activeSlot(FM_Log_state, 1) == &inner && inner.previous == &outer);
    FM_Log_scopeLeave(&inner, 0, 0); assert(FM_Log_activeSlot(FM_Log_state, 1) == &outer);
    FM_Log_scopeLeave(&outer, 0, 0); assert(!FM_Log_activeSlot(FM_Log_state, 1));
    /* The kernel's number is the record's task: a stock task 7 on core 1,
     * an interrupt handler as 255, and 0 for a task the service cannot name
     * or whose number does not fit, never 255. */
    log_test_context = (1u << 8) | 7u; assert(FM_Log_context() == ((1u << 8) | 7u));
    log_test_context = 255; assert(FM_Log_context() == 255u);
    log_test_context = 0; assert(FM_Log_context() == 0);
    log_test_native = 255; assert(FM_Log_context() == 0);
    log_test_native = 70000; assert(FM_Log_context() == 0);
    log_test_native = 254; assert(FM_Log_context() == 254u);
    log_test_native = 0;
    /* The unnamed task's scope is not the interrupt handler's. */
    FM_Log_scopeEnter(&outer, 1, 2, Callback_Draw, 0, 0);
    log_test_context = 255;
    FM_Log_scopeEnter(&inner, 3, 4, Callback_Query, 0, 0);
    assert(!inner.previous && FM_Log_activeSlot(FM_Log_state, 0) == &outer);
    assert(FM_Log_activeSlot(FM_Log_state, FM_LOG_TASKS) == &inner);
    FM_Log_scopeLeave(&inner, 0, 0);
    log_test_context = 0;
    FM_Log_scopeLeave(&outer, 0, 0);
    assert(!FM_Log_activeSlot(FM_Log_state, 0) && !FM_Log_activeSlot(FM_Log_state, FM_LOG_TASKS));
    log_test_context = 1;
#if FM_LOG_CORES == 4
    log_test_context = 255;
    FM_Log_scopeEnter(&outer, 1, 2, Callback_Draw, 0, 0);
    log_test_context = (2u << 8) | 255u;
    FM_Log_scopeEnter(&inner, 3, 4, Callback_Query, 0, 0);
    assert(!inner.previous);
    assert(FM_Log_activeSlot(FM_Log_state, FM_LOG_TASKS) == &outer);
    assert(FM_Log_activeSlot(FM_Log_state, 2 * (FM_LOG_TASKS + 1) + FM_LOG_TASKS) == &inner);
    FM_Log_scopeLeave(&inner, 0, 0);
    log_test_context = 255;
    FM_Log_scopeLeave(&outer, 0, 0);
    log_test_context = 0;
#endif
    assert(!FM_Log_state->count); FM_Log_state->lock.word = 0;
    assert(FM_LOG_INT(0, main, Callback_Activate, 9, 1, -17) == -17);
    assert(FM_Log_copy(0, ~0u, out, 16) == 2);
    assert(out[0].event == MenuCallback_Enter && out[1].event == MenuCallback_Exit);
    assert(out[1].invocation == out[0].sequence && out[1].argument1 == (unsigned int)-17);
    FM_Log_path(out[0].sequence, "FUJIMOD\\FILMS", "200TEST.JSN");
    n = FM_Log_copy(2, ~0u, out, 16);
    { char path[72] = {0}; for (i = 0; i < n; ++i) {
        assert(out[i].event == FilePath_Part);
        memcpy(path + out[i].argument0, &out[i].argument1, 12);
      } assert(!strcmp(path, "FUJIMOD\\FILMS\\200TEST.JSN")); }
    check_text(dump);
    fclose(dump);
    FM_Log_state = 0;
    assert(!pthread_create(&threads[0], 0, writer, (void *)0));
    assert(!pthread_create(&threads[1], 0, writer, (void *)1));
    pthread_join(threads[0], 0); pthread_join(threads[1], 0);
    assert(FM_Log_state->next_sequence == accepted[0] + accepted[1]);
    assert(FM_Log_state->count == FM_LOG_CAPACITY);
    cutoff = FM_Log_state->next_sequence - 5;
    i = 0;
    while ((n = (unsigned int)FM_Log_copy(i, cutoff, out, 16))) {
        assert(n <= 16);
        for (unsigned int j = 0; j < n; ++j) {
            assert(out[j].sequence > i && out[j].sequence <= cutoff);
            assert(out[j].argument0 == ~out[j].argument1 && out[j].callback == 42);
            assert(out[j].context == 1 || out[j].context == 257);
            i = out[j].sequence;
        }
    }
    assert(i == cutoff);
    FM_Log_state->next_sequence = ~0u;
    assert(FM_Log_write(Framework_Error, 0, 0, 0, 0, 0) == 1);
    assert(FM_Log_state->count == 1);
    return 0;
}
