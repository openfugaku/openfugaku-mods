/* A card for the importer: a request stays in flight until fake_card_finish. */
#include "card_stubs.h"
#include "fm_cardio.h"
#include "fm_cardio_medium.h"
#include <string.h>

struct fake_card fake_card = {.ready = 1};
static struct FM_CardioJob *active;
static struct FM_CardioEntry *listing;
static char *target;
static const char *wanted;
static int kind, room;

static int start(struct FM_CardioJob *job, int op)
{
    if (active || fake_card.refuse) return -1;
    memset(job, 0, sizeof *job);        /* as lib/cardio: the last job's results go */
    job->state = FM_CARDIO_BUSY;
    active = job;
    kind = op;
    return 0;
}

int FM_Cardio_ready(void) { return fake_card.ready; }
int FM_Cardio_busy(void) { return active != 0; }
int FM_Cardio_transferPending(void) { return 0; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return fake_card.ready ? FM_CardioEpochMedium(fake_card.epoch) : 0; }
unsigned int FM_Cardio_mediaEpoch(void) { return fake_card.epoch; }

void FM_Cardio_abandon(struct FM_CardioJob *job)
{
    job->state = FM_CARDIO_FAILED;
    active = 0;
}

int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                    struct FM_CardioEntry *entries, int capacity)
{
    (void)pattern;
    if (strcmp(folder, "FUJIMOD\\FILMS") || start(job, FM_CARDIO_LIST)) return -1;
    listing = entries;
    room = capacity;
    return 0;
}

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size)
{
    (void)folder;
    if (start(job, FM_CARDIO_READ)) return -1;
    ++fake_card.reads;
    wanted = name;
    target = buffer;
    room = size;
    return 0;
}

int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                    char *buffer, int length)
{
    (void)folder;
    if (medium != FM_CardioCurrentMedium()) return -1;
    if (start(job, FM_CARDIO_WRITE)) return -1;
    ++fake_card.writes;
    strcpy(fake_card.written, name);
    memcpy(fake_card.text, buffer, (size_t)length);
    fake_card.text[length] = 0;
    return 0;
}

void fake_card_finish(int ok)
{
    struct FM_CardioJob *const job = active;
    if (!job) return;
    if (ok && kind == FM_CARDIO_LIST)
        for (; job->count < fake_card.files && job->count < room; ++job->count) {
            strcpy(listing[job->count].name, fake_card.file[job->count].name);
            listing[job->count].attributes = 0x20;
            listing[job->count].bytes = (unsigned int)strlen(fake_card.file[job->count].text);
        }
    if (ok && kind == FM_CARDIO_READ)
        for (int i = 0; i < fake_card.files; ++i)
            if (!strcmp(fake_card.file[i].name, wanted)) {
                job->length = (int)strlen(fake_card.file[i].text);
                if (job->length > room) job->length = room;
                memcpy(target, fake_card.file[i].text, (size_t)job->length);
            }
    active = 0;
    job->state = ok ? FM_CARDIO_DONE : FM_CARDIO_FAILED;
}

void fake_card_sleep(void)
{
    struct FM_CardioJob *const job = active;
    fake_card_finish(0);
    if (job) job->status = FM_CARDIO_INTERRUPTED;
}
