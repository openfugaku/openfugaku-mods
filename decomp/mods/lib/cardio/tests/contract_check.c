/* The contract of fm_cardio.h over the host provider: statuses, what a camera
 * does not support, giving up and the buffer, and a removed SD card. */
#include "fm_cardio_host.h"
#include "fm_cardio_events.h"
#include "utest.h"

#include <string.h>

static struct FM_CardJobCompleted last;
static unsigned int completions, releases, foreign;

void cardio_host_event(const void *payload)
{
    last = *(const struct FM_CardJobCompleted *)payload;
    if (!last.job) { releases++; return; }
    completions++;
    foreign += last.job->state != last.state || last.job->status != last.status;
}

static struct FM_CardioJob job;
static char buffer[32];

static void begin(void)
{
    FM_CardioHost_reset();
    memset(&job, 0, sizeof job);
    memset(buffer, 0, sizeof buffer);
    completions = releases = foreign = 0;
}

static int finished(int start)
{
    if (start != FM_CARDIO_STARTED) return start;
    FM_CardioHost_answerAll();
    return job.status;
}

/* Two statuses with one number do not compile. */
static int known(int status)
{
    switch (status) {
    case FM_CARDIO_STARTED:
    case FM_CARDIO_REFUSED:
    case FM_CARDIO_MISSING:
    case FM_CARDIO_WRITES_REFUSED:
    case FM_CARDIO_TIMED_OUT:
    case FM_CARDIO_BAD_HANDLE:
    case FM_CARDIO_NO_DRIVE:
    case FM_CARDIO_CANCELED:
    case FM_CARDIO_UNSUPPORTED:
    case FM_CARDIO_MEDIUM_CHANGED:
    case FM_CARDIO_INTERRUPTED:
    case FM_CARDIO_WRITE_FAILED:
        return 1;
    }
    return 0;
}

UTEST(cardio, a_status_has_its_own_number)
{
    ASSERT_TRUE(known(FM_CARDIO_WRITE_FAILED));
    ASSERT_FALSE(known(1));
}

UTEST(cardio, a_started_job_ends_once_and_names_itself)
{
    begin();
    FM_CardioHost_put("A:\\FUJIMOD\\A.TXT", "text");
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "FUJIMOD", "A.TXT", buffer, sizeof buffer));
    EXPECT_EQ(FM_CARDIO_BUSY, job.state);
    EXPECT_TRUE(FM_Cardio_busy());
    const unsigned int first = job.generation;
    EXPECT_NE(0u, first);
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_DONE, job.state);
    EXPECT_EQ(4, job.length);
    EXPECT_STREQ("text", buffer);
    EXPECT_EQ(1u, completions);
    EXPECT_TRUE(last.job == &job && last.generation == first);
    EXPECT_FALSE(FM_Cardio_busy());
    EXPECT_EQ(FM_CARDIO_MISSING, finished(FM_Cardio_read(&job, "FUJIMOD", "B.TXT", buffer, sizeof buffer)));
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_NE(first, job.generation);
    EXPECT_EQ(2u, completions);
    EXPECT_EQ(0u, foreign);
}

UTEST(cardio, a_refused_start_changes_nothing)
{
    struct FM_CardioJob other = {0};
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_read(&job, "", "A.TXT", buffer, 1));
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "A.TXT", buffer, 0));
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "", "*.TXT"));
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_read(&other, "", "A.TXT", buffer, sizeof buffer));
    EXPECT_EQ(FM_CARDIO_IDLE, other.state);
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_DONE, job.state);
    FM_cardioHost.present = 0;
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_read(&other, "", "A.TXT", buffer, sizeof buffer));
}

UTEST(cardio, writes_create_replace_and_keep)
{
    begin();
    EXPECT_EQ(0, finished(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "FUJIMOD\\SUB", "A.TXT", "longer text", 11)));
    EXPECT_EQ(0, finished(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "FUJIMOD\\SUB", "A.TXT", "0123456789", 10)));
    EXPECT_STREQ("0123456789", FM_CardioHost_get("A:\\FUJIMOD\\SUB\\A.TXT"));
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "FUJIMOD\\SUB", "A.TXT", "ab", 2, 0)));
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "FUJIMOD\\SUB", "A.TXT", "cd", 2, 4)));
    EXPECT_STREQ("ab23cd6789", FM_CardioHost_get("A:\\FUJIMOD\\SUB\\A.TXT"));
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "NEW.TXT", "x", 1, 0)));
    EXPECT_STREQ("x", FM_CardioHost_get("A:\\NEW.TXT"));
    EXPECT_EQ(FM_CARDIO_MISSING, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "NONE.TXT", "x", 1, 4)));
    EXPECT_EQ(0, finished(FM_Cardio_readAt(&job, "FUJIMOD\\SUB", "A.TXT", buffer, 4, 4)));
    EXPECT_EQ(0, memcmp(buffer, "cd67", 5));
    EXPECT_EQ(0, finished(FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "", "NEW.TXT")));
    EXPECT_EQ(FM_CARDIO_MISSING, finished(FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "", "NEW.TXT")));
}

/* Stock reports a refused write as done; the text goes in again, then the old one goes back. */
UTEST(cardio, a_refused_write_is_tried_again)
{
    begin();
    FM_cardioHost.refuse_writes = 1;
    EXPECT_EQ(0, finished(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "A.TXT", "new", 3)));
    EXPECT_STREQ("new", FM_CardioHost_get("A:\\A.TXT"));
    FM_cardioHost.refuse_closes = 1;                /* the directory entry or the FAT */
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "A.TXT", "old", 3, 0)));
    EXPECT_STREQ("old", FM_CardioHost_get("A:\\A.TXT"));
    FM_cardioHost.refuse_writes = 2;
    EXPECT_EQ(FM_CARDIO_WRITE_FAILED, finished(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "", "A.TXT", "new", 3)));
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_EQ(0, FM_cardioHost.refuse_writes);
}

UTEST(cardio, a_replacement_that_is_refused_leaves_the_previous_text)
{
    static const struct { int writes, closes; } refused[] = { { 2, 0 }, { 0, 2 }, { 1, 1 } };
    for (unsigned int i = 0; i < sizeof refused / sizeof *refused; i++) {
        begin();
        FM_CardioHost_put("A:\\A.TXT", "old");
        FM_cardioHost.refuse_writes = refused[i].writes;
        FM_cardioHost.refuse_closes = refused[i].closes;
        EXPECT_EQ(FM_CARDIO_WRITE_FAILED,
                  finished(FM_Cardio_replace(&job, FM_CardioCurrentMedium(), "", "A.TXT", "longer", 6, "old", 3)));
        EXPECT_STREQ("old", FM_CardioHost_get("A:\\A.TXT"));
        EXPECT_FALSE(FM_Cardio_busy());
        EXPECT_EQ(1u, completions);
    }
    EXPECT_EQ(0, finished(FM_Cardio_replace(&job, FM_CardioCurrentMedium(), "", "A.TXT", "longer", 6, "old", 3)));
    EXPECT_STREQ("longer", FM_CardioHost_get("A:\\A.TXT"));
    /* Another job's refusal is not this one's. */
    FM_cardioHost.refused++;
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "A.TXT", "again!", 6, 0)));
    /* A new file has nothing to put back. */
    FM_cardioHost.refuse_writes = 2;
    EXPECT_EQ(FM_CARDIO_WRITE_FAILED,
              finished(FM_Cardio_replace(&job, FM_CardioCurrentMedium(), "", "B.TXT", "new", 3, 0, 0)));
}

UTEST(cardio, a_session_ends_at_a_refused_chunk)
{
    begin();
    ASSERT_EQ(0, finished(FM_Cardio_streamStart(&job, FM_CardioCurrentMedium(), "", "S.BIN", "abcd", 4, 0)));
    FM_cardioHost.refuse_writes = 1;
    EXPECT_EQ(FM_CARDIO_WRITE_FAILED, finished(FM_Cardio_streamWrite(&job, "efgh", 4, 1)));
    EXPECT_STREQ("abcd", FM_CardioHost_get("A:\\S.BIN"));
    EXPECT_FALSE(FM_Cardio_streamOpen(&job));
}

UTEST(cardio, a_listing_counts_what_it_could_not_store)
{
    struct FM_CardioEntry entries[2];
    begin();
    FM_CardioHost_put("A:\\FUJIMOD\\A.TXT", "1");
    FM_CardioHost_put("A:\\FUJIMOD\\B.TXT", "22");
    FM_CardioHost_put("A:\\FUJIMOD\\C.TXT", "333");
    FM_CardioHost_put("A:\\FUJIMOD\\D.JSN", "4444");
    ASSERT_EQ(0, finished(FM_Cardio_list(&job, "FUJIMOD", "*.TXT", entries, 2)));
    EXPECT_EQ(2, job.count);
    EXPECT_EQ(3, job.seen);
    EXPECT_STREQ("B.TXT", entries[1].name);
    EXPECT_EQ(2u, entries[1].bytes);
    ASSERT_EQ(0, finished(FM_Cardio_list(&job, "FUJIMOD", "*.OFR", entries, 2)));
    EXPECT_EQ(0, job.seen);
}

static int says_no(struct FM_CardioJob *unused) { (void)unused; return 0; }
static void on_closing(struct FM_CardioJob *unused) { (void)unused; }

UTEST(cardio, an_operation_without_its_capability_starts_nothing)
{
    struct FM_CardioEntry entries[1];
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    FM_cardioHost.capabilities = FM_CARDIO_SENSED_PRESENCE;
    const unsigned int jobs = FM_cardioJobs;
    EXPECT_FALSE(FM_Cardio_supports(FM_CARDIO_DELETES));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_list(&job, "", "*.*", entries, 1));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_listFolders(&job, "", entries, 1));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "", "A.TXT"));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_setReadOnly(&job, FM_CardioCurrentMedium(), "", "A.TXT", 1));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, 1));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_streamStart(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, 0));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_streamReadStart(&job, "", "A.TXT", buffer, 1, 0, 0));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, says_no, 0));
    EXPECT_EQ(FM_CARDIO_UNSUPPORTED, FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, 0, on_closing));
    EXPECT_EQ(FM_CARDIO_IDLE, job.state);
    EXPECT_EQ(jobs, FM_cardioJobs);
    EXPECT_FALSE(FM_CardioHost_pending());
    EXPECT_EQ(0u, completions);
}

UTEST(cardio, a_canceled_write_leaves_the_file)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    EXPECT_EQ(FM_CARDIO_CANCELED, finished(FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, says_no, 0)));
    EXPECT_STREQ("text", FM_CardioHost_get("A:\\A.TXT"));
    EXPECT_EQ(0u, FM_cardioHost.opens);
}

UTEST(cardio, an_abandoned_buffer_is_free_when_stock_returned_it)
{
    struct FM_CardioJob other = {0};
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    (void)FM_CardioHost_answer();                   /* the open: the read is under way */
    EXPECT_TRUE(FM_Cardio_transferPending());
    FM_Cardio_abandon(&job);
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_EQ(FM_CARDIO_REFUSED, job.status);
    EXPECT_EQ(1u, completions);
    EXPECT_TRUE(FM_Cardio_transferPending());
    EXPECT_TRUE(FM_Cardio_busy());
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_read(&other, "", "A.TXT", buffer, sizeof buffer));
    FM_CardioHost_answerAll();                      /* late: it closes the file, and names no job */
    EXPECT_FALSE(FM_Cardio_transferPending());
    EXPECT_FALSE(FM_Cardio_busy());
    EXPECT_EQ(1u, FM_cardioHost.closes);
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_EQ(1u, completions);
    EXPECT_EQ(1u, releases);
}

UTEST(cardio, a_transfer_outlives_the_hold)
{
    struct FM_CardioJob other = {0};
    char mine[32];
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    (void)FM_CardioHost_answer();
    FM_Cardio_abandon(&job);
    (void)FM_Cardio_busy();
    FM_cardioHost.milliseconds += 10002;
    EXPECT_FALSE(FM_Cardio_busy());
    EXPECT_TRUE(FM_Cardio_transferPending());       /* the queue goes on, the buffer is not free */
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&other, "", "A.TXT", mine, sizeof mine));
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_DONE, other.state);
    EXPECT_STREQ("text", mine);
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_FALSE(FM_Cardio_transferPending());
}

UTEST(cardio, the_watchdog_ends_a_job_stock_forgot)
{
    begin();
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    EXPECT_TRUE(FM_Cardio_busy());
    FM_cardioHost.milliseconds += 40002;
    EXPECT_FALSE(FM_Cardio_busy());
    EXPECT_EQ(FM_CARDIO_TIMED_OUT, job.status);
    EXPECT_EQ(1u, completions);
    FM_CardioHost_answerAll();
    EXPECT_EQ(1u, completions);
}

UTEST(cardio, a_write_belongs_to_one_sd_card)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    const FM_CardioMedium first = FM_CardioCurrentMedium();
    EXPECT_NE(0u, first);
    EXPECT_EQ(FM_CARDIO_MEDIUM_OK, (int)FM_CardioCheckMedium(first));
    EXPECT_EQ(FM_CARDIO_NO_MEDIUM, (int)FM_CardioCheckMedium(0));
    FM_cardioHost.present = 0;
    EXPECT_EQ(1u, FM_Cardio_mediaEpoch());
    EXPECT_EQ(0u, FM_CardioCurrentMedium());
    /* The answer for an SD card that is gone needs none in the slot. */
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_write(&job, first, "", "A.TXT", "x", 1)));
    FM_cardioHost.present = 1;
    EXPECT_EQ(1u, FM_Cardio_mediaEpoch());
    const FM_CardioMedium second = FM_CardioCurrentMedium();
    EXPECT_EQ(FM_CardioEpochMedium(1), second);
    EXPECT_EQ(FM_CARDIO_STALE_MEDIUM, (int)FM_CardioCheckMedium(first));
    EXPECT_EQ(FM_CARDIO_MEDIUM_OK, (int)FM_CardioCheckMedium(second));
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_write(&job, first, "", "A.TXT", "x", 1)));
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_writeAt(&job, first, "", "A.TXT", "x", 1, 0)));
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_delete(&job, first, "", "A.TXT")));
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_setReadOnly(&job, first, "", "A.TXT", 1)));
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_streamStart(&job, first, "", "A.TXT", "x", 1, 0)));
    EXPECT_EQ(FM_CARDIO_FAILED, job.state);
    EXPECT_EQ(6u, completions);
    EXPECT_FALSE(FM_CardioHost_pending());
    EXPECT_EQ(0u, FM_cardioHost.opens + FM_cardioHost.deletes);
    EXPECT_EQ(0, finished(FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer)));
    EXPECT_STREQ("text", buffer);
    /* The one in the camera can be written at once. */
    EXPECT_EQ(0, finished(FM_Cardio_write(&job, second, "", "A.TXT", "x", 1)));
    EXPECT_STREQ("x", FM_CardioHost_get("A:\\A.TXT"));
    EXPECT_EQ(0, finished(FM_Cardio_delete(&job, second, "", "A.TXT")));
}

UTEST(cardio, a_write_without_a_medium_starts_nothing)
{
    begin();
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_write(&job, 0, "", "A.TXT", "x", 1));
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_delete(&job, 0, "", "A.TXT"));
    EXPECT_EQ(FM_CARDIO_IDLE, job.state);
    EXPECT_EQ(0u, completions);
}

UTEST(cardio, another_sd_card_stops_a_write_between_two_requests)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "A.TXT", "x", 1, 0));
    (void)FM_CardioHost_answer();
    FM_CardioHost_replace();
    EXPECT_EQ(1u, FM_Cardio_mediaEpochSeen());
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, job.status);
    EXPECT_EQ(0u, FM_cardioHost.writes);
    EXPECT_EQ(0u, FM_cardioHost.closes);
    EXPECT_STREQ("text", FM_CardioHost_get("A:\\A.TXT"));
}

UTEST(cardio, a_delete_that_ends_on_another_sd_card_is_no_success)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "", "A.TXT"));
    FM_CardioHost_replace();
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, job.status);
}

UTEST(cardio, a_sleep_interrupts_and_keeps_the_medium)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    const FM_CardioMount mount = FM_CardioCurrentMount();
    EXPECT_NE(0u, mount);
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_writeAt(&job, medium, "", "A.TXT", "x", 1, 0));
    (void)FM_CardioHost_answer();
    FM_CardioHost_sleep();
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_INTERRUPTED, job.status);
    EXPECT_EQ(0u, FM_cardioHost.writes + FM_cardioHost.closes);
    EXPECT_EQ(FM_CARDIO_MEDIUM_OK, (int)FM_CardioCheckMedium(medium));
    EXPECT_NE(mount, FM_CardioCurrentMount());
    EXPECT_NE(0u, FM_CardioCurrentMount());
    EXPECT_EQ(0, finished(FM_Cardio_writeAt(&job, medium, "", "A.TXT", "x", 1, 0)));
    ASSERT_EQ(FM_CARDIO_STARTED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    (void)FM_CardioHost_answer();
    FM_CardioHost_sleep();
    FM_CardioHost_answerAll();
    EXPECT_EQ(FM_CARDIO_INTERRUPTED, job.status);
    EXPECT_EQ(0, finished(FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer)));
    EXPECT_STREQ("xext", buffer);
}

UTEST(cardio, a_session_is_one_file_and_one_medium)
{
    begin();
    ASSERT_EQ(0, finished(FM_Cardio_streamStart(&job, FM_CardioCurrentMedium(), "", "A.TXT", "0123", 4, 0)));
    EXPECT_TRUE(FM_Cardio_streamOpen(&job));
    EXPECT_EQ(FM_CARDIO_REFUSED, FM_Cardio_read(&job, "", "A.TXT", buffer, sizeof buffer));
    ASSERT_EQ(0, finished(FM_Cardio_streamWrite(&job, "45", 2, 1)));
    EXPECT_FALSE(FM_Cardio_sessionRetained(&job));
    EXPECT_STREQ("012345", FM_CardioHost_get("A:\\A.TXT"));
    ASSERT_EQ(0, finished(FM_Cardio_streamReadStart(&job, "", "A.TXT", buffer, 4, 1, 0)));
    EXPECT_EQ(0, memcmp(buffer, "1234", 5));
    ASSERT_EQ(0, finished(FM_Cardio_streamRead(&job, buffer, 4, 0)));
    EXPECT_EQ(1, job.length);
    EXPECT_TRUE(FM_Cardio_streamOpen(&job));
    FM_cardioHost.present = 0;
    (void)FM_Cardio_ready();
    FM_cardioHost.present = 1;
    EXPECT_EQ(FM_CARDIO_MEDIUM_CHANGED, finished(FM_Cardio_streamRead(&job, buffer, 4, 0)));
    EXPECT_FALSE(FM_Cardio_streamOpen(&job));
    EXPECT_EQ(5u, completions);
}

UTEST(cardio, a_session_ends_with_its_storage_session)
{
    begin();
    FM_CardioHost_put("A:\\A.TXT", "text");
    ASSERT_EQ(0, finished(FM_Cardio_streamReadStart(&job, "", "A.TXT", buffer, 2, 0, 0)));
    FM_CardioHost_sleep();
    EXPECT_EQ(FM_CARDIO_INTERRUPTED, finished(FM_Cardio_streamRead(&job, buffer, 2, 0)));
    EXPECT_FALSE(FM_Cardio_streamOpen(&job));
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    ASSERT_EQ(0, finished(FM_Cardio_streamStart(&job, medium, "", "A.TXT", "01", 2, 0)));
    FM_CardioHost_sleep();
    EXPECT_EQ(FM_CARDIO_INTERRUPTED, finished(FM_Cardio_streamWrite(&job, "23", 2, 1)));
    ASSERT_EQ(0, finished(FM_Cardio_streamStart(&job, medium, "", "A.TXT", "01", 2, 0)));
    FM_CardioHost_replace();
    EXPECT_EQ(FM_CARDIO_WRITES_REFUSED, finished(FM_Cardio_streamWrite(&job, "23", 2, 1)));
    EXPECT_FALSE(FM_Cardio_sessionRetained(&job));
    EXPECT_EQ(0u, FM_cardioHost.closes);
}

UTEST_MAIN();
