/* These cases use the real adapter and production target switches. The fake
 * native callbacks retain one request at a time; no producer may issue it. */
#include "fm_cardio_job_engine.h"
static void FM_session_open_write_length(struct FM_CardioJob *job, char *buffer, int length)
{
    assert(FM_Cardio_supports(FM_CARDIO_SEQUENTIAL_OFFSETS));
    assert(FM_Cardio_streamStart(job, FM_CardioCurrentMedium(), "BACKUP", "TEST.IMG", buffer, length, 0) == 0);
    assert(opens == 0 && writes == 0);
    FM_host_step();
    assert(opens == 1 && open_mode == 2);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(6, 0); /* missing path requires create mode */
    FM_host_step();
    assert(opens == 2 && open_mode == 1);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    ((unsigned int *)cardio_host_stock)[0] = (unsigned int)next_token;
    FM_host_step();
    assert(writes == 1 && seeks == 0 && job->state == FM_CARDIO_BUSY);
}

static void FM_session_open_write(struct FM_CardioJob *job, char *buffer)
{
    FM_session_open_write_length(job, buffer, 64);
}

static void FM_session_write_return(int bytes)
{
    batch_packet(XPP_CARDIO_WRITE_REQUEST, (unsigned int)(unsigned long)write_callback);
    write_callback(0, bytes);
    FM_host_step();
}

static void FM_session_close_return(void)
{
    batch_packet(close_size ? XPP_CARDIO_CLOSE_SIZED_REQUEST : XPP_CARDIO_CLOSE_REQUEST,
                 (unsigned int)(unsigned long)close_callback);
    ((unsigned int *)cardio_host_stock)[0] = 0;
    close_callback(0);
    FM_host_step();
}

static void FM_session_reset(void)
{
    reset();
    cardio_host_stock[0x4c] = 7;
}

static void FM_test_session_write(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64], other_buffer[64];
    unsigned int generation;
    struct FM_CardioStats stats;
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    assert(FM_Cardio_streamOpen(&job) && !FM_Cardio_busy());
    assert(!FM_Cardio_transferPending() && !FM_CardioWorker_idle());
    assert(FM_CardioWorker_next_wake_ms() == 0);
    generation = job.generation;
    assert(FM_Cardio_streamStart(&other, FM_CardioCurrentMedium(), "BACKUP", "OTHER.IMG", other_buffer, 64, 0) == -1);
    /* A parked session reserves one bank/token, not the global SD queue. */
    next_token = 0x22;
    assert(start_ordinary_read(&other, other_buffer) == 0);
    complete_batch_read(&other);
    assert(FM_Cardio_streamOpen(&job));
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == 0);
    assert(writes == 1 && job.state == FM_CARDIO_BUSY && job.generation != generation);
    FM_host_step();
    assert(writes == 2 && opens == 3 && seeks == 0);
    FM_session_write_return(64);
    assert(job.offset == 128 && FM_Cardio_streamOpen(&job));
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 1) == 0);
    FM_host_step();
    FM_session_write_return(64);
    assert(job.state == FM_CARDIO_BUSY && close_size == 192);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_streamOpen(&job));
    assert(FM_CardioWorker_idle() && FM_CardioWorker_next_wake_ms() == 0);
    FM_CardioXpp_getStats(&stats);
    assert(stats.session_resumes == 2 && stats.checkpoints == 1 && stats.written_bytes == 192);
    assert(stats.opens == 3 && stats.writes == 3 && stats.reads == 1 && stats.seeks == 0);
}

static void FM_test_session_read(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    assert(FM_Cardio_streamReadStart(&job, "BACKUP", "TEST.IMG", buffer, 64, 0, 0) == 0);
    assert(!opens);
    FM_host_step();
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    ((unsigned int *)cardio_host_stock)[0] = (unsigned int)next_token;
    FM_host_step();
    assert(reads == 1 && seeks == 0);
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 64);
    FM_host_step();
    assert(FM_Cardio_streamOpen(&job) && job.offset == 64 && !closes);
    assert(FM_Cardio_streamRead(&job, buffer, 64, 1) == 0);
    assert(reads == 1);
    FM_host_step();
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 7); /* short EOF read */
    FM_host_step();
    assert(job.state == FM_CARDIO_BUSY && closes == 1 && close_size == 0);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && job.offset == 71 && job.length == 7);
    assert(opens == 1 && reads == 2 && seeks == 0 && FM_CardioWorker_idle());
}

static void FM_test_session_checkpoint(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    assert(FM_Cardio_streamClose(&job) == 0);
    assert(!closes && job.state == FM_CARDIO_BUSY);
    FM_host_step();
    assert(closes == 1 && close_size == 64);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && job.offset == 64);
    next_token = 0x22;
    assert(FM_Cardio_streamStartAt(&job, FM_CardioCurrentMedium(), "BACKUP", "TEST.IMG", buffer, 64, 64, 1) == 0);
    FM_host_step();
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    ((unsigned int *)cardio_host_stock)[0] = (unsigned int)next_token;
    FM_host_step();
    assert(open_mode == 2 && seek_offset == 1);
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    FM_host_step();
    assert(seek_offset == 64);
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    FM_host_step();
    FM_session_write_return(64);
    assert(close_size == 128 && job.state == FM_CARDIO_BUSY);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && job.offset == 128 && opens == 3 && seeks == 2);
}

static void FM_test_session_checkpoint_foreign(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64], other_buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    batch_packet(0xffff, 0);
    /* Cleanup can close immediately, but foreign activity must still gate
     * the following operation even after the close callback succeeds. */
    assert(FM_Cardio_streamClose(&job) == 0);
    FM_host_step();
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_sessionRetained(&job));
    assert(start_ordinary_read(&other, other_buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_ordinary_read(&other, other_buffer) == 0);
    complete_batch_read(&other);
    assert(FM_CardioWorker_idle());
}

/* A full 64 MiB request sequence, without fake time advances or overlapping
 * transfers. The native fake never dereferences this reusable DMA buffer. */
static void FM_test_session_bulk(void)
{
    enum { CHUNK = 128 * 1024, CHUNKS = 512, CHECKPOINT_CHUNKS = 32 };
    static char buffer[CHUNK];
    struct FM_CardioJob job = {0};
    struct FM_CardioStats stats;
    FM_session_reset();
    for (unsigned int i = 0; i < CHUNKS; ++i) {
        int final = i % CHECKPOINT_CHUNKS == CHECKPOINT_CHUNKS - 1;
        if (!i) {
            FM_session_open_write_length(&job, buffer, CHUNK);
        } else if (i % CHECKPOINT_CHUNKS == 0) {
            assert(FM_Cardio_streamStartAt(&job, FM_CardioCurrentMedium(), "BACKUP", "TEST.IMG", buffer,
                                           CHUNK, i * CHUNK, final) == 0);
            FM_host_step();
            assert(open_mode == 2);
            batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
            open_callback(0, next_token);
            ((unsigned int *)cardio_host_stock)[0] = (unsigned int)next_token;
            FM_host_step();
            assert(seek_offset == 1);
            batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
            seek_callback(0);
            FM_host_step();
            assert(seek_offset == i * CHUNK);
            batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
            seek_callback(0);
            FM_host_step();
        } else {
            assert(FM_Cardio_streamWrite(&job, buffer, CHUNK, final) == 0);
            FM_host_step();
        }
        FM_session_write_return(CHUNK);
        if (final) {
            assert(job.state == FM_CARDIO_BUSY && close_size == (int)((i + 1) * CHUNK));
            FM_session_close_return();
            assert(!FM_Cardio_sessionRetained(&job));
        } else {
            assert(FM_Cardio_streamOpen(&job));
        }
        assert(job.state == FM_CARDIO_DONE && job.offset == (i + 1) * CHUNK);
    }
    FM_CardioXpp_getStats(&stats);
    assert(now == 100000 && FM_CardioWorker_idle());
    assert(stats.opens == 17 && stats.seeks == 30 && stats.writes == 512 && stats.closes == 16);
    assert(stats.session_resumes == 496 && stats.checkpoints == 16);
    assert(stats.written_bytes == 64u * 1024u * 1024u);
    assert(stats.opens + stats.seeks + stats.writes + stats.closes == 575);
}

static void FM_test_session_foreign(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    unsigned int generation;
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    generation = job.generation;
    ((unsigned int *)cardio_host_stock)[1] = 0x99;
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == -1);
    assert(job.generation == generation && job.offset == 64 && FM_Cardio_streamOpen(&job));
    ((unsigned int *)cardio_host_stock)[1] = 0;
    batch_packet(0xffff, 0); /* an unknown stock request revokes continuation */
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 1) == 0);
    FM_host_step();
    FM_session_write_return(64);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE);
}

static void FM_test_session_medium(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    device[0x114 / 4] = -1;
    (void)FM_Cardio_mediaEpoch();
    device[0x114 / 4] = 1;
    FM_host_step();
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_WRITES_REFUSED);
    assert(!FM_Cardio_streamOpen(&job) && writes == 1 && !closes && FM_CardioWorker_idle());
}

static void FM_test_session_quiesce(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    FM_host_closing = 1;
    assert(FM_Cardio_streamClose(&job) == -1);
    FM_host_step();
    assert(job.state == FM_CARDIO_BUSY && closes == 1 && close_size == 64);
    assert(!FM_CardioWorker_idle());
    FM_session_close_return();
    assert(FM_CardioWorker_idle() && !FM_Cardio_streamOpen(&job));
}

static void FM_test_session_close_budget(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    FM_cardioLeaks = XPP_CARDIO_MAX_LEAKS;
    FM_cardioHalted = 1;
    assert(FM_Cardio_streamClose(&job) == 0);
    FM_host_step();
    assert(closes == 1 && close_size == 64);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && FM_CardioWorker_idle());
}

static void FM_test_session_lost_dma(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == 0);
    FM_host_step();
    now += XPP_CARDIO_REQUEST_TIMEOUT_MS + 2;
    (void)FM_Cardio_busy();
    assert(job.lost && FM_Cardio_transferPending() && job.state == FM_CARDIO_BUSY);
    now += FM_CARDIO_JOB_TIMEOUT_MS + 2;
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_FAILED && FM_Cardio_transferPending());
    assert(opens == 2 && writes == 2 && !FM_CardioWorker_idle());
    /* A late transfer closes its original handle at the acknowledged prefix;
     * no user buffer or job pointer is reused to retry the lost transfer. */
    FM_session_write_return(64);
    assert(closes == 1 && close_size == 64 && !FM_Cardio_transferPending());
    FM_session_close_return();
    assert(FM_CardioWorker_idle() && job.state == FM_CARDIO_FAILED);
}

static void FM_test_session_short_first(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(7);
    assert(job.state == FM_CARDIO_BUSY && closes == 1 && close_size == 0);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_FAILED && job.status == -2 && !FM_Cardio_streamOpen(&job));
}

static void FM_test_session_lost_seek(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    assert(FM_Cardio_streamReadStart(&job, "BACKUP", "TEST.IMG", buffer, 64, 64, 0) == 0);
    FM_host_step();
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    FM_host_step();
    assert(seeks == 1 && seek_offset == 64 && !reads);
    now += XPP_CARDIO_REQUEST_TIMEOUT_MS + 2;
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_FAILED && job.lost && opens == 1 && !reads);
    seek_callback(0);
    FM_host_step();
    assert(closes == 1 && !reads);
    FM_session_close_return();
    assert(FM_CardioWorker_idle());
}
