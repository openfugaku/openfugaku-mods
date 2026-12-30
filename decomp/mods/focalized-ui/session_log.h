#ifndef FOCALIZED_SESSION_LOG_H
#define FOCALIZED_SESSION_LOG_H

/* The session's records in the shared event ring (session_log.c; lib/log):
 * Focalized_Phase, Focalized_Key, Focalized_Guard and Focalized_Output of
 * lib/log/include/events.def. Recorded on every body, on the UI task. */

struct FM_LogRecord;

/* Focalized_Phase, from the phase's only writer (session.c). */
void Focalized_logPhase(unsigned int from, unsigned int next, unsigned int cause);
/* Focalized_Key: a key offered to the open app. Only a press or a release is
 * recorded; `phase` is the body's raw phase word, `session_phase` the
 * session's phase when the key came. */
void Focalized_logKey(unsigned int code, unsigned int phase, int press, int release,
                      unsigned int session_phase);
/* Focalized_Guard and Focalized_Output: each word is compared with the one
 * seen last and a change recorded once. Called by the two above; a body
 * whose words change without a key may call it at its own messages. */
void Focalized_logLook(void);
/* The body's two words, named once at its start; 0 for a word it has not. */
typedef unsigned int (*Focalized_LogWord)(void);
void Focalized_logWords(Focalized_LogWord guard, Focalized_LogWord output);
/* The ring's records in order, the newest `capacity` of them when it holds
 * more, through FM_Log_copy into `out`; how many. A file of these
 * records is what lib/log/decode.py reads. */
unsigned int Focalized_logSnapshot(struct FM_LogRecord *out, unsigned int capacity);

#endif
