#ifndef FM_DEBUG_DEPLOY_H
#define FM_DEBUG_DEPLOY_H
/* Which mod payload starts (decomp/mods/wifi-debug/DESIGN.md, "State"). Two
 * record files alternate; the one with the higher sequence is current. Pure
 * logic over two file operations: the worker owns it after the start. */
#include <stdint.h>

#define FM_DEPLOY_MAGIC 0x47424458u /* "XDBG" */
#define FM_DEPLOY_VERSION 1u

typedef struct FM_DeploySlot {
    uint32_t bytes;  /* size of the slot's payload file; 0: the slot holds nothing */
    uint32_t proven; /* it has run from an ordinary start */
    uint8_t sha256[32];
} FM_DeploySlot;

typedef struct FM_DeployRecord {
    uint32_t magic, version, sequence, generation;
    FM_DeploySlot slot[2];
    uint32_t committed; /* 0: none, else slot + 1 */
    uint32_t trial;     /* 0: none, else slot + 1 */
    uint32_t tried;     /* the trial was authorized and started */
    uint32_t previous;  /* the slot committed before this one: 0: none, else slot + 1 */
    uint32_t original;  /* the slot that still holds what the SD card started before setup; 0: none */
    uint32_t reserved[6];
    uint32_t crc32;     /* of everything before it */
} FM_DeployRecord;
_Static_assert(sizeof(FM_DeployRecord) == 144, "deployment record layout");

typedef enum FM_DeployHealth {
    FM_DeployHealth_NONE,      /* neither file exists: never set up */
    FM_DeployHealth_GOOD,
    FM_DeployHealth_UNCERTAIN, /* see DESIGN.md; the best valid record still names the committed slot */
} FM_DeployHealth;

typedef struct FM_DeployStore {
    /* FM_DEBUG_FILE_*; a read of another size than asked is an error. */
    int (*read)(void *context, int index, void *data, uint32_t bytes);
    int (*write)(void *context, int index, const void *data, uint32_t bytes);
    void *context;
} FM_DeployStore;

typedef struct FM_Deploy {
    const FM_DeployStore *store;
    FM_DeployHealth health;
    int current;            /* which file `record` came from */
    int valid[2];
    FM_DeployRecord record; /* all zero when no file is valid */
} FM_Deploy;

/* STORAGE: a write failed or did not read back, so whether the change holds is
 * known only at the next start. */
enum { FM_DEPLOY_OK, FM_DEPLOY_REFUSED, FM_DEPLOY_STORAGE };

void FM_Deploy_load(FM_Deploy *deploy, const FM_DeployStore *store);
/* The slot SAVE writes, or -1 while it must not: with a trial waiting, or before the
 * committed payload has proven itself. */
int FM_Deploy_freeSlot(const FM_Deploy *deploy);
/* Before the free slot's file changes: no record names its old contents. */
int FM_Deploy_withdraw(FM_Deploy *deploy, int slot);
/* The file is complete: make it the trial under a new generation. */
int FM_Deploy_offer(FM_Deploy *deploy, int slot, uint32_t bytes, const uint8_t sha256[32]);
/* The client authorized this trial for this start. */
int FM_Deploy_try(FM_Deploy *deploy, uint32_t slot, uint32_t generation, const uint8_t sha256[32]);
int FM_Deploy_confirm(FM_Deploy *deploy, uint32_t slot, uint32_t generation, const uint8_t sha256[32]);
/* Only the trial of this generation. */
int FM_Deploy_dropTrial(FM_Deploy *deploy, uint32_t generation);
/* The committed payload ran from an ordinary start. */
int FM_Deploy_prove(FM_Deploy *deploy);
/* Go back to the payload committed before, whose file the caller has checked, or to
 * none when there was none. Doing it again undoes it. */
int FM_Deploy_revert(FM_Deploy *deploy);
/* The user chose record file `index` as the truth. A trial it names is given up. */
int FM_Deploy_repair(FM_Deploy *deploy, int index);
#endif
