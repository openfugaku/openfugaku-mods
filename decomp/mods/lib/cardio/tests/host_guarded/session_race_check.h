/* Adversarial interleavings of the public session API. Native callbacks and
 * the existing host worker drive the real adapter; no private state is set. */
static void FM_test_session_parked_abandon(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64], other_buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    next_token = 0x22;
    assert(start_ordinary_read(&other, other_buffer) == 0);
    FM_Cardio_abandon(&job);
    FM_host_step();
    assert(other.state == FM_CARDIO_BUSY && !closes);
    assert(FM_Cardio_sessionRetained(&job));
    complete_batch_read(&other);
    /* Once the ordinary request releases the global queue, the owner must
     * honor the previously latched abandon without a second caller retry. */
    assert(job.state == FM_CARDIO_BUSY && closes == 2 && close_size == 64);
    assert(FM_Cardio_sessionRetained(&job) && !FM_CardioWorker_idle());
    FM_session_close_return();
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_CANCELED);
    assert(!FM_Cardio_sessionRetained(&job) && FM_CardioWorker_idle());
}

static struct FM_CardioJob *FM_session_race_job;
static char *FM_session_race_buffer;

static void FM_abandon_running_session(void)
{
    /* The callback's medium check calls the host presence function while
     * the bank is RUNNING, after claiming the completed native write. */
    assert(FM_CardioWorker_owner());
    FM_Cardio_abandon(FM_session_race_job);
}

static void FM_test_session_running_abandon(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_race_job = &job;
    inject_presence_action = FM_abandon_running_session;
    FM_session_write_return(64);
    assert(!inject_presence_action);
    assert(job.state == FM_CARDIO_BUSY && closes == 1 && writes == 1);
    assert(FM_Cardio_sessionRetained(&job));
    FM_session_close_return();
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_CANCELED);
    assert(!FM_Cardio_sessionRetained(&job) && FM_CardioWorker_idle());
}

static void FM_test_session_queued_resume_abandon(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == 0);
    assert(writes == 1 && job.state == FM_CARDIO_BUSY);
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && !FM_Cardio_transferPending());
    assert(FM_Cardio_sessionRetained(&job));
    FM_host_step();
    assert(writes == 1 && closes == 1 && close_size == 64);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_FAILED && !FM_Cardio_sessionRetained(&job));
    assert(FM_CardioWorker_idle());
}

static void FM_advance_competing_session_chunk(void)
{
    assert(FM_Cardio_streamWrite(FM_session_race_job, FM_session_race_buffer, 64, 0) == 0);
    FM_host_step();
    FM_session_write_return(64);
    assert(FM_Cardio_streamOpen(FM_session_race_job) && FM_session_race_job->offset == 128);
}

static void FM_test_session_stale_resume(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64], next_buffer[64];
    unsigned int generation;
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    generation = job.generation;
    FM_session_race_job = &job;
    FM_session_race_buffer = next_buffer;
    /* Delay one producer after its parked-bank lookup; a second producer
     * completes another chunk before the first reserves the active slot. */
    FM_host_enter_action = FM_advance_competing_session_chunk;
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 0) == -1);
    assert(!FM_host_enter_action && job.generation != generation && job.offset == 128);
    assert(writes == 2 && FM_Cardio_streamOpen(&job));
    assert(FM_Cardio_streamWrite(&job, buffer, 64, 1) == 0);
    FM_host_step();
    FM_session_write_return(64);
    assert(close_size == 192);
    FM_session_close_return();
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_sessionRetained(&job));
    assert(FM_CardioWorker_idle());
}

static void FM_test_session_lost_close(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    unsigned int generation;
    FM_session_reset();
    FM_session_open_write(&job, buffer);
    FM_session_write_return(64);
    assert(FM_Cardio_streamClose(&job) == 0);
    FM_host_step();
    generation = job.generation;
    assert(closes == 1 && !FM_Cardio_transferPending());
    now += XPP_CARDIO_REQUEST_TIMEOUT_MS + 2;
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_FAILED && job.lost && !FM_Cardio_transferPending());
    assert(FM_Cardio_sessionRetained(&job) && !FM_CardioWorker_idle());
    /* A timed-out close remains a native owner even without data DMA. */
    FM_session_close_return();
    assert(job.state == FM_CARDIO_FAILED && job.generation == generation);
    assert(!FM_Cardio_sessionRetained(&job) && FM_CardioWorker_idle());
}
