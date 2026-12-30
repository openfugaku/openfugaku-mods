/* Memory and CPU cost: the receiver's storage must stay within 96 KiB and a
 * second of audio must be cheap. The check prints what it measures; the
 * Cortex-A7 figure in README.md comes from the arm32 object's instruction
 * count (see report.md), not from this host run. */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "utest.h"

#include "acoustic_modem.h"
#include "frame_source.h"

static uint64_t storage[96 * 1024 / 8];
static float mono[FS_MAX_SAMPLES];
static int16_t stereo[2 * 4096];

/* The host suite enforces the wall timeout. Charge only this process's
 * CPU use to the receiver when CI schedules other jobs alongside it. */
static double cpu_seconds(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) abort();
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

UTEST(perf, receiver_storage)
{
    unsigned size = am_receiver_size();
    EXPECT_LE(size, 96u * 1024u);
    EXPECT_GE(size, 32u * 1024u); /* it does keep a preamble of window energies */
}

UTEST(perf, seconds_of_audio_per_second)
{
    static uint8_t symbols[FS_MAX_SYMBOLS];
    static const uint8_t payload[] = {
        0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
        0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
        0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
        0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
    };
    struct am_receiver *r = (struct am_receiver *)storage;
    int count = fs_build(payload, sizeof payload, AM_PROFILE_ROBUST, symbols, sizeof symbols);
    unsigned total = fs_modulate(symbols, (unsigned)count, AM_PROFILE_ROBUST, mono, FS_MAX_SAMPLES);
    double seconds = 0.0, elapsed;
    int repeats, k;

    ASSERT_GT((int)total, 0);
    repeats = (int)(10.0 * 48000.0 / (double)total) + 1;
    am_init(r);
    elapsed = cpu_seconds();
    for (k = 0; k < repeats; k++) {
        unsigned at;
        for (at = 0; at < total; at += 4096) {
            unsigned take = total - at < 4096 ? total - at : 4096;
            fs_interleave(mono + at, take, 1.0, 1.0, stereo);
            am_feed(r, stereo, take);
        }
        seconds += (double)total / 48000.0;
        am_restart(r); /* keep listening: the cost is the front end, not the frame */
    }
    elapsed = cpu_seconds() - elapsed;
    printf("receiver storage %u bytes; %.1f s of audio in %.3f CPU s: %.2f ms per audio second\n",
           am_receiver_size(), seconds, elapsed, 1000.0 * elapsed / seconds);
    EXPECT_LT(1000.0 * elapsed / seconds, 100.0);
}

UTEST(perf, status_is_cheap)
{
    struct am_receiver *r = (struct am_receiver *)storage;
    struct am_status st;
    double elapsed;
    int i;
    am_init(r);
    elapsed = cpu_seconds();
    for (i = 0; i < 100000; i++) am_status(r, &st);
    elapsed = cpu_seconds() - elapsed;
    EXPECT_LT(elapsed, 0.05); /* 100k status reads well under 50 ms */
    EXPECT_EQ(AM_LISTENING, st.state);
}

UTEST_MAIN()
