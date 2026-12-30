/* Focalized UI's session records in the shared event ring (lib/log): the
 * session's phase changes, the key presses and releases the open app is
 * offered, and the changes of two words a body may have, its memory guard
 * and the display stock composes for (Focalized_logWords; a body that names
 * none records none). The layouts are Focalized_Phase,
 * Focalized_Key, Focalized_Guard and Focalized_Output in
 * lib/log/include/events.def; lib/log/decode.py prints them.
 *
 * Every body records the same. What it costs: a phase change is one record
 * (it was one text record before); a key with the app open is one record
 * for its press and one for its release, and two calls that compare a word
 * with the one seen last. Repeats and stock's own notifications are not
 * recorded: they come several times a second and would turn the ring over.
 * With the app closed nothing here is called.
 *
 * A write is lib/log's one attempt: no wait, no allocation, no file. */
#include "fm_log.h"
#include "session_log.h"

/* The two words as they were when a record last compared them. */
static unsigned int guard_seen, output_seen;

static Focalized_LogWord guard_word, output_word;

void Focalized_logWords(Focalized_LogWord guard, Focalized_LogWord output)
{
    guard_word = guard;
    output_word = output;
}

void Focalized_logLook(void)
{
    const unsigned int guard = guard_word ? guard_word() : 0u;
    const unsigned int output = output_word ? output_word() : 0u;
    if (guard != guard_seen) {
        (void)FM_Log_write(Focalized_Guard, 0, guard, guard_seen, 0, 0);
        guard_seen = guard;
    }
    if (output != output_seen) {
        (void)FM_Log_write(Focalized_Output, 0, output, output_seen, 0, 0);
        output_seen = output;
    }
}

void Focalized_logPhase(unsigned int from, unsigned int next, unsigned int cause)
{
    Focalized_logLook();
    (void)FM_Log_write(Focalized_Phase, cause, next, from, 0, 0);
}

void Focalized_logKey(unsigned int code, unsigned int phase, int press, int release,
                      unsigned int session_phase)
{
    if (!press && !release) return;
    Focalized_logLook();
    (void)FM_Log_write(Focalized_Key, code, phase, (release ? 1u : 0u) | session_phase << 8, 0, 0);
}

unsigned int Focalized_logSnapshot(struct FM_LogRecord *out, unsigned int capacity)
{
    const struct FM_LogState *log = FM_Log_state;
    const unsigned int newest = log ? log->next_sequence : 0u;
    unsigned int count = 0, busy = 0;
    /* The newest `capacity` records when the ring holds more. */
    unsigned int after = newest > capacity ? newest - capacity : 0u;
    while (count < capacity) {
        const int got = FM_Log_copy(after, newest, out + count, capacity - count);
        if (got < 0) {
            /* A writer holds the ring for a few instructions. */
            if (++busy > 8u) break;
            continue;
        }
        if (!got) break;
        count += (unsigned int)got;
        after = out[count - 1u].sequence;
    }
    return count;
}
