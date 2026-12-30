/* No-op forms of the FM log macros for X-Processor Pro mod code.
 *
 * lib/log records through memory, tasks, timer-clock and critical-sections.
 * An X-Processor Pro body without a selected log provider keeps the same log
 * statements, with the expression the macro wraps preserved, and nothing is
 * recorded. The arguments that only feed the ring (event and callback names,
 * owners, values) are discarded unexpanded, so the event enumerations are not
 * needed. The no-op is a call so a bare statement stays warning-free.
 */
#ifndef XPP_LOG_H
#define XPP_LOG_H

static inline unsigned int xpp_log_discard(void) { return 0; }

#define FM_LOG_PTR(p) ((unsigned int)(unsigned long)(p))
#define FM_LOG_TEXT(text, value) xpp_log_discard()
#define FM_LOG(event, owner, a, b) xpp_log_discard()
#define FM_Log_write(...) xpp_log_discard()
#define FM_Log_path(invocation, folder, name) xpp_log_discard()
/* The wrapped expression still runs: it is the work the statement brackets. */
#define FM_LOG_INT(owner, fn, kind, input, history, expression) \
    ({ int xpp_log_result_ = (expression); xpp_log_result_; })
#define FM_LOG_VOID(owner, fn, kind, input, history, expression) do { expression; } while (0)

#endif
