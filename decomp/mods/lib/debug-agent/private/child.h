#ifndef FM_DEBUG_CHILD_H
#define FM_DEBUG_CHILD_H
/* The mod payload the agent runs, by the loader's own contract
 * (xh2_payload.h). UI task only, except where noted. */
#include <stdint.h>

#include "xh2_payload.h"

#define FM_DEBUG_RETIRED 8

typedef enum FM_DebugChildState {
    FM_DebugChildState_NONE,
    FM_DebugChildState_RUNNING,
    FM_DebugChildState_FINISHED, /* its idle call returned XH2_PAYLOAD_FINISHED */
    FM_DebugChildState_STOPPED,  /* by request */
    FM_DebugChildState_FAILED,   /* its start returned nonzero; like the loader, nothing calls it again */
    FM_DebugChildState_STARTING, /* inside its start */
} FM_DebugChildState;

typedef enum FM_DebugChildSource {
    FM_DebugChildSource_NONE,
    FM_DebugChildSource_COMMITTED, /* started by itself after power-on */
    FM_DebugChildSource_TRIAL,
    FM_DebugChildSource_LIVE,
    FM_DebugChildSource_PREVIOUS,  /* the other slot, chosen with the Q button */
} FM_DebugChildSource;

/* Why a payload was not started. */
typedef enum FM_DebugLoad {
    FM_DebugLoad_OK,
    FM_DebugLoad_FILE,     /* missing or unreadable */
    FM_DebugLoad_IDENTITY, /* its size or SHA-256 is not the expected one */
    FM_DebugLoad_HEADER,   /* not a payload of this loader version, or its sizes disagree */
    FM_DebugLoad_ADDRESS,  /* outside the payload range, or over a used or retired one */
    FM_DebugLoad_MEMORY,   /* a page is already in use */
    FM_DebugLoad_CRC,
    FM_DebugLoad_RUNNING,  /* another payload runs */
} FM_DebugLoad;

typedef struct FM_DebugExtent {
    uint64_t start, end;
} FM_DebugExtent;

/* Which payload it is and how it stands. */
typedef struct FM_DebugChildStatus {
    uint32_t state;           /* an FM_DebugChildState */
    uint32_t source;          /* an FM_DebugChildSource */
    uint32_t slot;            /* 0 or 1 for a slot's file */
    int32_t start_result;
    uint32_t file_bytes, image_crc32;
    uint8_t sha256[32];
    uint32_t started;         /* the tick its start returned */
} FM_DebugChildStatus;
_Static_assert(sizeof(FM_DebugChildStatus) == 60, "only whole words");

typedef struct FM_DebugChild {
    FM_DebugChildStatus now;  /* another task reads it with FM_DebugChild_read */
    uint32_t changes;         /* odd while `now` changes */
    uint32_t events, idles;
    int32_t idle_wait;
    uint32_t idle_due;
    FM_DebugExtent extent;
    FM_DebugExtent retired[FM_DEBUG_RETIRED]; /* written memory nothing may load over again */
    uint32_t retired_count;
    struct xh2_payload_header header;
} FM_DebugChild;
extern FM_DebugChild FM_DebugChild_current;

/* What the caller expects the payload file to be. */
typedef struct FM_DebugChildFile {
    uint32_t bytes; /* 0: there is none */
    uint8_t sha256[32];
    uint32_t source, slot;
} FM_DebugChildFile;

/* What payloads get: the loader's services and, when asked, the switch for their menu. */
void FM_DebugChild_setServices(const struct xh2_payload_services *loader, int offer_switch);
/* Load a payload file straight to its link address and start it. */
FM_DebugLoad FM_DebugChild_startFile(const char *path, const FM_DebugChildFile *expected, uint32_t ticks);
/* The same from memory that holds the whole file. */
FM_DebugLoad FM_DebugChild_startMemory(const uint8_t *file, const FM_DebugChildFile *expected, uint32_t ticks);
/* Whether startMemory would accept this header now, apart from a running payload. */
FM_DebugLoad FM_DebugChild_check(const struct xh2_payload_header *header, uint32_t file_bytes);
int FM_DebugChild_event(uint32_t id, uint32_t parameter, uint32_t ticks);
void FM_DebugChild_idle(uint32_t ticks);
/* Stop calling it and give back what it holds of the loader. */
void FM_DebugChild_stop(void);

/* Any task: the payload's status, all of one moment. Nonzero when it kept changing. */
int FM_DebugChild_read(FM_DebugChildStatus *status);
/* Any task: checks a header against the layout, not against memory in use. */
FM_DebugLoad FM_DebugChild_checkHeader(const struct xh2_payload_header *header, uint32_t file_bytes);
#endif
