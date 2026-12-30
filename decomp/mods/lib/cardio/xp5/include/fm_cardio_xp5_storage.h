/* Private to cardio/xp5 and its variants: the worker's requests, and what a
 * variant does for one kind of stock file call. */
#ifndef FM_CARDIO_XP5_STORAGE_H
#define FM_CARDIO_XP5_STORAGE_H

#include "../../include/fm_cardio_provider.h"

typedef uint32_t u32;

#define FM_CARDIO_XP5_FAILED 0x13       /* the file wrappers' failure */
#define PATH_BYTES 64

enum { OP_OPEN = 1, OP_READ, OP_WRITE, OP_CLOSE, OP_SEEK, OP_MKDIR, OP_LIST, OP_UNLINK };

struct request {
    volatile u32 used;
    int op;
    void (*callback)(void);
    int handle;
    int size;
    void *buffer;
    long long offset;
    int mode;
    char path[PATH_BYTES];
};

#define TX_THREAD_BYTES 0x158u       /* sizeof(TX_THREAD) in their ThreadX build */
#define WORKER_STACK_BYTES 0x2000u
/* With the lowest stock threads: below the UI thread (6) and above the idle
 * threads, which run at 15 on the X-E5 1.12. */
#define WORKER_PRIORITY 13u
struct FM_CardioXp5Thread {
    int stock_id;                    /* the stock task it runs as, else 0 */
    unsigned long long control[TX_THREAD_BYTES / 8];
    unsigned long long stack[WORKER_STACK_BYTES / 8];
};

/* storage.c */
/* The SD card's drive number: 0 = "A:" (single-slot bodies such as X-E5 1.12),
 * 1 = "B:" (dual-slot bodies such as X-H2S 7.30, where "A:" is CFexpress). */
int FM_CardioXp5_drive(void);
int FM_CardioXp5_makeFolder(const char *path);
int FM_CardioXp5_list(const char *path, int filter, struct FM_CardioJob *job);
int FM_CardioXp5_missing(const char *path, int sure);

/* A variant. The entry takes the 32-bit argument as 64 bits. */
void FM_CardioXp5_run(struct request *request);
int FM_CardioXp5_startThread(struct FM_CardioXp5Thread *, void (*entry)(unsigned long long), u32 argument);
void FM_CardioXp5_stopThread(struct FM_CardioXp5Thread *);
int FM_CardioXp5_openFolder(const char *path, unsigned int *folder);
int FM_CardioXp5_readFolder(unsigned int folder, void *entry);
int FM_CardioXp5_closeFolder(unsigned int folder);
unsigned int FM_CardioXp5_capabilities(void);
/* Stock holds the SD card at `now` (ms): no job begins. FM_Cardio_captureHold and
 * FM_Cardio_captureHeld (fm_cardio_capture.h) as the variant keeps them. */
int FM_CardioXp5_stockHolds(unsigned int now);
/* After it: the worker must look again, held or not. */
int FM_CardioXp5_stockWatched(void);
void FM_CardioXp5_captureHold(int on, unsigned int now);
int FM_CardioXp5_captureHeld(unsigned int now);

#endif
