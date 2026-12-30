#ifndef FM_SETTINGS_NO_LOG_H
#define FM_SETTINGS_NO_LOG_H
/* Bodies without an event ring: a statement compiles to nothing, and an
 * expression it wraps still runs. The no-op is a call so a bare statement
 * stays warning-free. */
static inline unsigned int settings_log_discard(void) { return 0; }
#define FM_LOG(event, owner, a, b) settings_log_discard()
#define FM_Log_write(...) settings_log_discard()
#define FM_LOG_INT(owner, fn, kind, input, history, expression) \
    ({ int settings_log_result = (expression); settings_log_result; })
#define FM_LOG_VOID(owner, fn, kind, input, history, expression) do { expression; } while (0)
#endif
