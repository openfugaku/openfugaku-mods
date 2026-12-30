/* The session's records through the real recorder (lib/log/log.c with its
 * host services, lib/log/tests/host.c): what session_log.c writes for a
 * phase change, a key and a change of the body's two words, and the
 * snapshot through FM_Log_copy. The snapshot is written to the file named
 * on the command line, as SAVE LOG writes it to the SD card;
 * test_session_log.py decodes that file with lib/log/decode.py. */
#include <assert.h>
#include <stdio.h>
#include "fm_log.h"
#include "session_log.h"

extern _Thread_local unsigned int log_test_context, log_test_tick;

static unsigned int guard = 1, output = 1;
static unsigned int guard_word(void) { return guard; }
static unsigned int output_word(void) { return output; }

int main(int argc, char **argv)
{
    static struct FM_LogRecord all[64], newest[4];
    unsigned int count, index;
    FILE *file;
    assert(argc == 2);
    log_test_context = 1;

    /* A body that names no word records no guard and no output. */
    log_test_tick = 10;
    Focalized_logPhase(0, 1, 3);
    assert(Focalized_logSnapshot(all, 64) == 1 && all[0].event == Focalized_Phase);

    /* The words as first seen, then each change once. */
    Focalized_logWords(guard_word, output_word);
    log_test_tick = 20;
    Focalized_logPhase(1, 2, 4);
    log_test_tick = 30;
    Focalized_logKey(0x1c, 0, 1, 0, 2);
    /* A repeat is no record. */
    Focalized_logKey(0x1c, 0x40, 0, 0, 2);
    Focalized_logKey(0x1c, 0x80, 0, 1, 2);
    output = 2;
    log_test_tick = 40;
    Focalized_logKey(0x10, 0, 1, 0, 2);
    Focalized_logLook();
    guard = 3;
    log_test_tick = 50;
    Focalized_logPhase(2, 0, 7);

    count = Focalized_logSnapshot(all, 64);
    assert(count == 10);
    for (index = 0; index < count; ++index) assert(all[index].sequence == index + 1);
    /* A buffer smaller than the ring's content takes the newest. */
    assert(Focalized_logSnapshot(newest, 4) == 4);
    assert(newest[0].sequence == 7 && newest[3].sequence == 10);

    file = fopen(argv[1], "wb");
    assert(file && fwrite(all, sizeof all[0], count, file) == count && !fclose(file));
    return 0;
}
