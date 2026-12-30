#ifndef FM_DEBUG_PROTOCOL_H
#define FM_DEBUG_PROTOCOL_H
/* The wire format inside the TLS session, little endian. The host's copy is
 * tools/live_debug/wifi_protocol.py; the library's tests/test_protocol.py compares them. */
#include <stdint.h>

#define FM_DEBUG_PROTOCOL_VERSION 1u
#define FM_DEBUG_REQUEST_MAGIC 0x31515844u /* "DXQ1" */
#define FM_DEBUG_REPLY_MAGIC 0x31525844u   /* "DXR1" */
#define FM_DEBUG_DATA_BYTES 0x4000u        /* most data in one request or reply */
#define FM_DEBUG_IDENTITY "xh2-wifi-debug"

struct FM_DebugRequest {
    uint32_t magic;
    uint16_t operation, flags;
    uint32_t tag, size; /* size: bytes of data that follow */
    uint64_t a, b;
};
_Static_assert(sizeof(struct FM_DebugRequest) == 32, "request layout");

typedef struct FM_DebugReply {
    uint32_t magic, status, tag, size;
    uint64_t value;
} FM_DebugReply;
_Static_assert(sizeof(FM_DebugReply) == 24, "reply layout");

enum FM_DebugOperation {
    FM_DEBUG_INFO = 1,
    FM_DEBUG_READ,         /* a: address, b: bytes */
    FM_DEBUG_READV,        /* data: FM_DebugSpan[]; the reply joins the spans */
    FM_DEBUG_WRITE,        /* a: address; flag 1: the bytes are code */
    FM_DEBUG_PATCH,        /* data: FM_DebugPatchWord[] */
    FM_DEBUG_CALL,         /* data: FM_DebugCall */
    FM_DEBUG_SHELL,        /* data: a command, no terminator */
    FM_DEBUG_FILE_READ,    /* a: offset, b: bytes; data: path. value: bytes there were */
    FM_DEBUG_FILE_WRITE,   /* data: path; contents: the staged data */
    FM_DEBUG_FILE_DELETE,  /* data: path */
    FM_DEBUG_STAGE_BEGIN,  /* a: total bytes */
    FM_DEBUG_STAGE_DATA,   /* a: offset; data */
    FM_DEBUG_STAGE_END,    /* data: SHA-256 of it all */
    FM_DEBUG_START,        /* start the staged payload now, or with a = 1 only check it. value: FM_DebugLoad */
    FM_DEBUG_STOP,
    FM_DEBUG_SAVE,         /* the staged payload becomes the trial. value: generation, or FM_DEBUG_SAVE_* */
    FM_DEBUG_TRY,          /* data: FM_DebugAuthorization. value: FM_DebugLoad */
    FM_DEBUG_CONFIRM,      /* data: FM_DebugAuthorization */
    FM_DEBUG_REVERT,       /* drop the trial, or else go back to the payload committed before, or to none.
                              a: generation, b: committed | trial << 8, as the record has them */
    FM_DEBUG_REPAIR,       /* a: record file to keep */
    FM_DEBUG_LOG,          /* a: position. value: position of the first byte returned */
    FM_DEBUG_SEED,         /* data: 32 random bytes. Only the first of a start is stored */
    FM_DEBUG_RESTART,      /* a: seconds until the wake-up; b: FM_DEBUG_RESTART_UNPROVEN */
    FM_DEBUG_NETWORK_OFF,
};
#define FM_DEBUG_WRITE_CODE 1u
#define FM_DEBUG_START_CHECK_ONLY 1u
#define FM_DEBUG_RESTART_UNPROVEN 0x54534554u
#define FM_DEBUG_SAVE_COMMITTED_DAMAGED 1u /* REFUSED: the committed file is not what it was; go back first */

enum FM_DebugStatus {
    FM_DEBUG_OK,
    FM_DEBUG_BAD_REQUEST,
    FM_DEBUG_BAD_ADDRESS, /* value: the page */
    FM_DEBUG_REFUSED,     /* the camera's state does not allow it */
    FM_DEBUG_MISMATCH,    /* a word, size or hash is not the expected one */
    FM_DEBUG_FILE,        /* value: FM_DEBUG_FILE_* */
    FM_DEBUG_BUSY,        /* the UI task did not take the job in time, or still has an earlier one */
    FM_DEBUG_FAILED,
    FM_DEBUG_UNCERTAIN,   /* it may or may not have happened: look again, at the latest after the next start */
};

typedef struct FM_DebugSpan {
    uint64_t address;
    uint32_t bytes, reserved;
} FM_DebugSpan;

typedef struct FM_DebugCall {
    uint64_t address, arguments[8];
    uint32_t on_ui, milliseconds;
} FM_DebugCall;

typedef struct FM_DebugAuthorization {
    uint8_t start_number[16]; /* from INFO: random, made at this start */
    uint32_t generation, slot; /* 0 or 1 */
    uint8_t sha256[32];
} FM_DebugAuthorization;

typedef struct FM_DebugInfo {
    uint32_t protocol, bytes;
    uint32_t firmware;
    uint32_t seeded;   /* a client's random bytes were stored in this start */
    uint32_t steady_since; /* the tick from which the UI task has come round without a gap */
    uint32_t reserved;
    uint8_t start_number[16];
    uint32_t ticks, started, events, idles, last_idle;
    uint32_t boot, boot_load;
    uint32_t ipv4; /* the camera's, in host order; 0 without a network */
    /* The running payload. */
    uint32_t child_state, child_source, child_slot;
    int32_t child_start_result;
    uint32_t child_started, child_events, child_idles, child_file_bytes, child_crc32;
    uint8_t child_sha256[32];
    uint32_t retired_count;
    /* Deployment records. */
    uint32_t health, current, valid[2];
    FM_DeployRecord record;
    uint32_t staged_bytes, staged_ready;
    FM_DebugRange payloads[FM_DEBUG_PAYLOAD_RANGES];
    uint64_t staging, staging_end, agent, agent_end;
    FM_DebugExtent retired[FM_DEBUG_RETIRED];
} FM_DebugInfo;
_Static_assert(sizeof(FM_DebugInfo) == 504, "information layout");
#endif
