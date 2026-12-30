/* Files on the SD card while stock owns it (README.md).
 *
 *     static struct FM_CardioJob job;    // in memory the storage task may write
 *     FM_Cardio_list(&job, "X70MOD\\FILMSIM", "*.TXT", entries, 32);
 *     ... later: if (job.state == FM_CARDIO_DONE) ...
 *
 * The caller owns the job and its buffer. A start answers FM_CARDIO_STARTED,
 * or why nothing started. A started job ends exactly once, DONE or FAILED
 * with a status, and FM_CardJobCompleted (fm_cardio_events.h) names it; the
 * completion can arrive before the start returns. One job runs at a time
 * across every caller.
 *
 * Folders are relative to the SD card's root ("X70MOD\\FILMSIM"), names are
 * 8.3. Which task completes a job is the camera's business.
 *
 * Not here: the phase of a shot (camera-state), when to load at power-on
 * (fm_cardio_pace.h), replacing a file through a verified copy (safe-files). */
#ifndef FM_CARDIO_H
#define FM_CARDIO_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_cardio_medium.h"

/* job->state */
enum { FM_CARDIO_IDLE, FM_CARDIO_BUSY, FM_CARDIO_DONE, FM_CARDIO_FAILED };

/* job->op */
enum {
    FM_CARDIO_LIST = 1, FM_CARDIO_READ, FM_CARDIO_WRITE, FM_CARDIO_WRITE_AT, FM_CARDIO_DELETE,
    FM_CARDIO_READ_AT, FM_CARDIO_STREAM_WRITE, FM_CARDIO_STREAM_READ, FM_CARDIO_LIST_FOLDERS,
    FM_CARDIO_READ_ONLY,
};

/* What a start answers and what a job ends with. Other statuses are stock's. */
enum {
    FM_CARDIO_STARTED = 0,
    /* A start: another job holds the queue, stock is busy or an argument is bad. Nothing changed;
     * try again. A job: its caller abandoned it. */
    FM_CARDIO_REFUSED = -1,
    /* No such file. A listing of a missing folder is DONE without entries. */
    FM_CARDIO_MISSING = 6,
    /* The medium of a write or a delete (fm_cardio_medium.h) is not the SD card in the camera any
     * more: nothing read from one SD card is written to another. The job ends FAILED with it and
     * sends no request. Writes that belong to the SD card in the camera go on. */
    FM_CARDIO_WRITES_REFUSED = -19,
    /* The watchdog failed the job: no answer from stock for 40 s, or a lost request. */
    FM_CARDIO_TIMED_OUT = -20,
    /* An open reported a handle that must not reach stock. */
    FM_CARDIO_BAD_HANDLE = -23,
    /* Stock has not registered the SD card's drive. */
    FM_CARDIO_NO_DRIVE = -24,
    /* `proceed` answered 0, or the session was abandoned. */
    FM_CARDIO_CANCELED = -25,
    /* This camera never does it. Nothing starts. */
    FM_CARDIO_UNSUPPORTED = -26,
    /* A reading session's SD card was removed or replaced between two chunks. */
    FM_CARDIO_MEDIUM_CHANGED = -27,
    /* A closed storage session cut the job off (the camera slept, or a computer took the SD card
     * over USB). It says nothing about the file: a reader reads it again. A written file may be
     * old, new or partly written, and its writer writes it again if the medium is still the same. */
    FM_CARDIO_INTERRUPTED = -28,
    /* The SD card refused the write, also where stock reported it as done. */
    FM_CARDIO_WRITE_FAILED = -29,
};

/* What only some cameras do. An operation without it answers
 * FM_CARDIO_UNSUPPORTED (sensed presence and the watchdog are properties). */
enum FM_CardioCapability {
    FM_CARDIO_SENSED_PRESENCE = 1u << 0,    /* removals are observed; without it the epoch never moves */
    FM_CARDIO_LISTING = 1u << 1,
    FM_CARDIO_LISTED_FOLDERS = 1u << 2,     /* listAll reports folders beside files */
    FM_CARDIO_FOLDER_LISTING = 1u << 3,     /* listFolders */
    FM_CARDIO_RANGE_READS = 1u << 4,
    FM_CARDIO_RANGE_WRITES = 1u << 5,       /* without it writeAt at offset 0 replaces the file */
    FM_CARDIO_SEQUENTIAL_READS = 1u << 6,
    FM_CARDIO_SEQUENTIAL_WRITES = 1u << 7,
    FM_CARDIO_SEQUENTIAL_OFFSETS = 1u << 8, /* a write session can start at an offset */
    FM_CARDIO_CHECKED_WRITES = 1u << 9,
    FM_CARDIO_CLOSING_WRITES = 1u << 10,    /* writeChecked takes `closing` */
    FM_CARDIO_DELETES = 1u << 11,
    FM_CARDIO_READ_ONLY_ATTRIBUTE = 1u << 12,
    FM_CARDIO_WATCHDOG = 1u << 13,
    FM_CARDIO_REPORTS_CHANGES = 1u << 14,   /* FM_CardChanged comes without anyone looking at the slot */
};
bool FM_Cardio_supports(enum FM_CardioCapability);

struct FM_CardioEntry {
    char name[13];                      /* "200BARNG.TXT" */
    unsigned char attributes;           /* FAT attribute byte */
    unsigned int bytes;
};

/* An entry with the file's last-write time: seconds from 1970-01-01 in the
 * camera's civil time, 0 when the camera reports none. */
struct FM_CardioTimedEntry {
    struct FM_CardioEntry entry;
    unsigned int written;
};
_Static_assert(sizeof(struct FM_CardioTimedEntry) == 24, "a timed entry is an entry plus one word");

struct FM_CardioJob {
    volatile int state;                 /* FM_CARDIO_IDLE... */
    int op;
    volatile int status;                /* FM_CARDIO_STARTED (0), or why the job failed */
    volatile int step;
    volatile int handle;
    volatile int length;                /* read: bytes read; write: bytes to write */
    volatile int count;                 /* list: entries stored */
    volatile int seen;                  /* list: entries that matched, stored or not */
    struct FM_CardioEntry *entries;
    int capacity, size, open_mode;
    unsigned int offset;
    char *buffer;
    char folder[40], pattern[16], name[16];
    unsigned int generation;            /* new and nonzero at each start of this job */
    int (*proceed)(struct FM_CardioJob *job);
    void (*closing)(struct FM_CardioJob *job);
    const char *previous;               /* FM_Cardio_replace: what the file holds now */
    int previous_length;
    volatile int lost;                  /* a request of this job was given up; stock may still serve it */
    volatile int executing;             /* `proceed` runs at the open's execution, not on the starting task */
    FM_CardioMedium medium;             /* write, delete: the medium its data belongs to; else the one it began on */
    unsigned int mount;                 /* the storage session the job's handle belongs to */
};

/* ---- the SD card ---- */

/* 1 when an SD card can be used now. After a sleep it is 0 until the camera knows whether this is the
 * same SD card (cardio/exr2/medium). */
int FM_Cardio_ready(void);
/* Advances when the SD card was taken out, replaced or changed on a computer.
 * What was read belongs to the epoch it was read in. A removal is observed
 * when anyone asks while the slot is empty, or at once where the camera
 * reports the contact. */
unsigned int FM_Cardio_mediaEpoch(void);
/* The same without looking at the slot. */
unsigned int FM_Cardio_mediaEpochSeen(void);

/* ---- the queue ---- */

/* Make ready now, on the calling task, instead of at the first start. Where stock's allocator accepts
 * only stock tasks, call it from one. 0, or negative when the camera cannot. */
int FM_Cardio_prepare(void);

/* 1 while a job of anyone runs, an abandoned request holds the queue, or stock
 * holds the SD card (X-Processor 5: fm_cardio_capture.h). After an answer of 1 an
 * FM_CardJobCompleted follows. It also advances the watchdog, so a waiting caller
 * polls it. */
int FM_Cardio_busy(void);
/* 1 while stock's own storage work is under way. Not every camera can tell: a
 * caller does not link where nothing answers it. */
int FM_Cardio_stockBusy(void);
/* The same apart from the work of this job's own session or batch. */
int FM_Cardio_stockBusyBesides(const struct FM_CardioJob *job);
#ifdef XPP_CARDIO_SETTLED_QUIET_MS
/* 1 while the caller sees that stock's own chain of SD card requests has ended, as when PLAY's entry job
 * has shown its picture. Listings and reads then start XPP_CARDIO_SETTLED_QUIET_MS after stock's last
 * request instead of XPP_CARDIO_MEDIA_QUIET_MS. Every other gate stays; writes, deletes, sessions and
 * FM_Cardio_stockBusy keep the full time. The caller takes it back when stock leaves that state. */
void FM_Cardio_stockSettled(int settled);
#endif
/* Fail the job at once with FM_CARDIO_REFUSED. The queue is held until stock
 * returns the request, or for at most 10 s where no transfer is pending. The
 * buffer is free only when FM_Cardio_transferPending is 0. A session closes
 * its file; keep its job until FM_Cardio_sessionRetained is 0. */
void FM_Cardio_abandon(struct FM_CardioJob *job);
/* 1 while a transfer of any job, abandoned ones included, may still move its
 * buffer. No time limit: only stock can end it. */
int FM_Cardio_transferPending(void);

extern struct FM_CardioJob *volatile FM_cardioActive;
/* A completion is being published: the queue is free, the state not yet set. */
extern volatile int FM_cardioPublishing;
/* Jobs started since power-on, the last generation, late answers dropped, and
 * jobs the watchdog failed. */
extern volatile unsigned int FM_cardioJobs, FM_cardioGeneration, FM_cardioStale, FM_cardioTimeouts;
/* Nonzero while an abandoned job holds the queue. */
extern volatile int FM_cardioHold;

/* ---- whole files ---- */

/* Files that match `pattern`; hidden, system and dot entries are left out. */
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                   struct FM_CardioEntry *entries, int capacity);
/* Files and folders; `attributes` tells them apart. */
int FM_Cardio_listAll(struct FM_CardioJob *job, const char *folder, const char *pattern,
                      struct FM_CardioEntry *entries, int capacity);
int FM_Cardio_listAllTimed(struct FM_CardioJob *job, const char *folder, const char *pattern,
                           struct FM_CardioTimedEntry *entries, int capacity);
/* The folders directly in `folder`: attributes 0x10, bytes 0. */
int FM_Cardio_listFolders(struct FM_CardioJob *job, const char *folder,
                          struct FM_CardioEntry *entries, int capacity);
/* Up to size-1 bytes and a NUL. */
int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name,
                   char *buffer, int size);
/* Creates the folders and replaces the file at exactly `length` bytes. `medium` is the one the data was
 * read from or the operation began on, never one fetched for this call; 0 starts nothing. */
int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                    char *buffer, int length);
/* FM_Cardio_write that asks first. `proceed` is asked before the file is
 * touched; 0 ends the job FM_CARDIO_CANCELED with nothing created or
 * truncated. It can be asked again when stock runs the open, arbitrarily late,
 * with job->executing 1: there it only reads memory and takes microseconds.
 * `closing` (optional) runs after the whole buffer was written and before the
 * close, which then carries the written size. */
int FM_Cardio_writeChecked(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                           char *buffer, int length, int (*proceed)(struct FM_CardioJob *),
                           void (*closing)(struct FM_CardioJob *));
/* One file, never a pattern or a folder. */
int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name);
/* Set (1) or clear (0) the file's read-only attribute; nothing else is written. */
int FM_Cardio_setReadOnly(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                          int option);

/* ---- ranges ---- */

/* `length` reports the bytes read; no NUL. */
int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder, const char *name,
                     char *buffer, int length, unsigned int offset);
/* Bytes past the range stay. Offset 0 creates a missing file; at any other
 * offset the file must exist and reach it. */
int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                      char *buffer, int length, unsigned int offset);

/* FM_Cardio_writeAt of a whole file over the text it holds now, which the caller still has. If the SD card
 * refuses the new text twice, the file gets `previous` back at its own length and the job ends
 * FM_CARDIO_WRITE_FAILED. previous_length 0: nothing to put back. Both buffers belong to the job until it
 * ends. */
int FM_Cardio_replace(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                      char *buffer, int length, const char *previous, int previous_length);

/* ---- sequential ----
 * A session belongs to its job: the job starts nothing else until it is closed.
 * Between chunks the queue is free for other jobs. Each chunk is a job of its
 * own, with a new generation and completion. An intermediate chunk's DONE
 * acknowledges the buffer only; the final chunk or the close makes the file
 * durable, and a failed chunk closes at the last acknowledged byte. */
int FM_Cardio_streamStart(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                          char *buffer, int length, int final);
int FM_Cardio_streamStartAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                            char *buffer, int length, unsigned int offset, int final);
int FM_Cardio_streamWrite(struct FM_CardioJob *job, char *buffer, int length, int final);
/* `length` reports the bytes read, fewer at the end of the file. */
int FM_Cardio_streamReadStart(struct FM_CardioJob *job, const char *folder, const char *name,
                              char *buffer, int length, unsigned int offset, int final);
int FM_Cardio_streamRead(struct FM_CardioJob *job, char *buffer, int length, int final);
int FM_Cardio_streamClose(struct FM_CardioJob *job);
/* 1 when the session waits for its next chunk or its close. */
int FM_Cardio_streamOpen(const struct FM_CardioJob *job);
/* 1 while the camera still holds the session's file, a close under way included. */
int FM_Cardio_sessionRetained(const struct FM_CardioJob *job);

/* ---- batches ----
 * A run of jobs from one caller. Where stock's own work is counted, a run that
 * nobody interrupted goes on without waiting for quiet; elsewhere the calls do
 * nothing. End the batch before the job does anything else. */
void FM_Cardio_beginBatch(struct FM_CardioJob *job);
void FM_Cardio_endBatch(struct FM_CardioJob *job);

#endif
