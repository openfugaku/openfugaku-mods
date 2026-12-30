/* The confirmation is refused on an SD card it did not read, and then starts
 * over with the one in the camera. The real attempts.c and store.c run on SD
 * cards of two files each; the steps are those of runtime.c in short. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "attempts.h"
#include "x70_cardio_store.h"

#define FOLDER "/FUJIMOD/SYSTEM/X70-110/"
struct sd_card { char state[32], health[32]; };
static struct sd_card one, other, *slot;
static FM_CardioMedium medium;          /* of the SD card in the slot */
static bool asleep;
static unsigned int requests, change_before, attempts, waits, pauses;
static void (*change)(void);

/* ---- lib/cardio ----------------------------------------------------------- */
int FM_Cardio_busy(void) { return 0; }
int FM_Cardio_ready(void) { return slot && !asleep; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return FM_Cardio_ready() ? medium : 0; }
void FM_Cardio_abandon(struct FM_CardioJob *job) { job->state = FM_CARDIO_FAILED; }
int x70_lifetime_stopping(void) { return 0; }
bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds) { (void)task; (void)milliseconds; return true; }

static char *file(const char *name) { return name[0] == 'S' ? slot->state : slot->health; }
static int end(struct FM_CardioJob *job, int status)
{
    job->status = status;
    job->state = status ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    return 0;
}
static void request(void)
{
    if (change && ++requests == change_before) { void (*now)(void) = change; change = 0; now(); }
}
int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size)
{
    (void)folder; (void)size;
    request();
    strcpy(buffer, file(name));
    job->length = (int)strlen(buffer);
    return end(job, 0);
}
static int write_file(struct FM_CardioJob *job, FM_CardioMedium expected, const char *name, const char *text, int length)
{
    request();
    if (!expected || expected != medium) return end(job, FM_CARDIO_WRITES_REFUSED);
    memcpy(file(name), text, (size_t)length);
    return end(job, 0);
}
int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium expected, const char *folder, const char *name,
                     char *buffer, int length)
{ (void)folder; return write_file(job, expected, name, buffer, length); }
int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium expected, const char *folder, const char *name,
                        char *buffer, int length, unsigned int offset)
{ (void)folder; assert(!offset); return write_file(job, expected, name, buffer, length); }
int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium expected, const char *folder, const char *name)
{ (void)job; (void)expected; (void)folder; (void)name; assert(0); return -1; }
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                    struct FM_CardioEntry *entries, int capacity)
{ (void)job; (void)folder; (void)pattern; (void)entries; (void)capacity; assert(0); return -1; }

/* ---- The steps ------------------------------------------------------------ */
static struct x70_cardio_store store;
static FM_CardioMedium confirmed;
static void (*wake)(void);

bool FM_ReleaseAttempt_waitForSdCard(void)
{
    if (!FM_Cardio_ready() && wake) { waits++; wake(); }
    return FM_Cardio_ready();
}

bool FM_ReleaseAttempt_confirm(bool last)
{
    const struct x70_ota_file_ops *ops = x70_cardio_store_ops(&store);
    char text[32] = {0};
    void *file_;
    attempts++;
    assert(last == (attempts == FM_RELEASE_ATTEMPTS));
    confirmed = 0;
    if (!x70_cardio_store_bind(&store)) return false;
    if (ops->open(ops->context, FOLDER "STATE.JSN", X70_OTA_OPEN_READ, &file_)) return false;
    assert(ops->read(ops->context, file_, text, sizeof text) > 0);
    ops->close(ops->context, file_);
    if (strncmp(text, "release 1", 9)) return true;     /* it did not start from this SD card */
    strcpy(strchr(text, ':'), ": confirmed");
    if (ops->open(ops->context, FOLDER "STATE.JSN", X70_OTA_OPEN_WRITE, &file_)) return false;
    const int result = ops->write(ops->context, file_, text, (unsigned int)strlen(text));
    ops->close(ops->context, file_);
    if (result) return false;
    confirmed = store.medium;
    return true;
}

bool FM_ReleaseAttempt_close(void)
{
    if (!confirmed) return true;
    x70_cardio_store_init(&store, 1);
    return x70_cardio_store_bind(&store) == confirmed &&
        !x70_cardio_store_overwrite(&store, FOLDER "HEALTH.JSN", "closed", 6);
}

void FM_ReleaseAttempt_pause(unsigned int milliseconds) { assert(milliseconds >= 1000); pauses++; }

/* ---- Scenarios ------------------------------------------------------------ */
static void swap(void) { slot = &other; medium++; }
static void edited(void) { medium++; }                  /* the same SD card, changed on a computer */
static void woken(void) { asleep = false; }

static void start(unsigned int before, void (*what)(void))
{
    strcpy(one.state, "release 1: running  ");
    strcpy(one.health, "open  ");
    slot = &one;
    medium = 1;
    requests = attempts = waits = pauses = 0;
    change_before = before;
    change = what;
    x70_cardio_store_init(&store, 1);
    FM_ReleaseAttempts_run();
}

int main(void)
{
    unsigned int before;
    start(0, 0);
    assert(attempts == 1 && !strncmp(one.state, "release 1: confirmed", 20) && !strncmp(one.health, "closed", 6));

    /* STATE.JSN's read and write, and HEALTH.JSN's write. */
    for (before = 1; before <= 3; before++) {
        /* The same SD card, as a new medium: refused once, then confirmed. */
        start(before, edited);
        assert(attempts <= 2 && pauses == attempts - 1);
        assert(!strncmp(one.state, "release 1: confirmed", 20) && !strncmp(one.health, "closed", 6));

        /* Another SD card gets nothing of the first one, and it is not retried. */
        strcpy(other.state, "release 7: running");
        strcpy(other.health, "open");
        start(before, swap);
        assert(attempts <= 2 && !strcmp(other.state, "release 7: running") && !strcmp(other.health, "open"));
    }

    /* Waiting for the camera to wake takes no attempt. */
    asleep = true;
    wake = woken;
    start(0, 0);
    assert(waits == 1 && attempts == 1 && !strncmp(one.health, "closed", 6));
    return 0;
}
