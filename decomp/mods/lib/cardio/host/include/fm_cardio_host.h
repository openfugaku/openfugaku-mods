/* The host's SD card, and stock's answers under a test's control. */
#ifndef FM_CARDIO_HOST_H
#define FM_CARDIO_HOST_H

#include "../../include/fm_cardio.h"

struct FM_CardioHost {
    int present;
    unsigned int capabilities;          /* enum FM_CardioCapability bits */
    unsigned int milliseconds;
    int fail;                           /* the next answer is this status, with nothing done */
    int refuse_writes, refuse_closes;   /* the SD card refuses this many more, and stock reports them as done */
    unsigned int refused;
    unsigned int opens, reads, writes, closes, deletes;
};
extern struct FM_CardioHost FM_cardioHost;

/* An empty SD card in the slot, every capability, no jobs. */
void FM_CardioHost_reset(void);
/* A file, with its folder. */
void FM_CardioHost_put(const char *path, const char *text);
/* What a file holds, or 0. */
const char *FM_CardioHost_get(const char *path);
/* Another SD card, seen to replace this one; the files stay. */
void FM_CardioHost_replace(void);
/* The camera sleeps and wakes with the same SD card: every open file ends. */
void FM_CardioHost_sleep(void);
/* 1 while a request waits for its answer. */
int FM_CardioHost_pending(void);
/* Answer the oldest request; 0 when none waits. */
int FM_CardioHost_answer(void);
void FM_CardioHost_answerAll(void);

#endif
