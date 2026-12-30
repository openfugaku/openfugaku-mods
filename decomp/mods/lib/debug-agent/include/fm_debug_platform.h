#ifndef FM_DEBUG_PLATFORM_H
#define FM_DEBUG_PLATFORM_H
/* What the debug agent needs from a camera. Everything here may block except
 * where a comment says UI task: those return promptly. */
#include <stdint.h>

/* Addresses the agent may use, end exclusive. No two overlap. */
typedef struct FM_DebugRange {
    uint64_t start, end;
} FM_DebugRange;
#define FM_DEBUG_PAYLOAD_RANGES 2
typedef struct FM_DebugLayout {
    FM_DebugRange payloads[FM_DEBUG_PAYLOAD_RANGES]; /* a mod payload lies in one of them as a whole */
    uint64_t staging, staging_end;
    uint64_t agent, agent_end;
} FM_DebugLayout;
const FM_DebugLayout *FM_DebugPlatform_layout(void);
/* The firmware this build is for, its version as hexadecimal digits (0x533). */
uint32_t FM_DebugPlatform_firmware(void);

/* Time. Ticks are 10 ms and wrap. */
uint32_t FM_DebugPlatform_ticks(void);
uint64_t FM_DebugPlatform_counter(void); /* free running */
uint32_t FM_DebugPlatform_clock(void);   /* the camera's date and time as one number */
void FM_DebugPlatform_sleep(uint32_t milliseconds);

/* Start the one worker task on `stack`; nonzero on failure. UI task. */
int FM_DebugPlatform_startWorker(void (*entry)(void), void *stack, uint32_t bytes);
/* Put off the camera's automatic power-off once. UI task. */
void FM_DebugPlatform_keepAwake(void);

/* Memory. Each answers for the whole 4 KiB page that holds `address`. */
int FM_DebugPlatform_readable(uint64_t address);  /* Normal memory this code may read */
int FM_DebugPlatform_writable(uint64_t address);
int FM_DebugPlatform_free(uint64_t address);      /* writable, and nothing has used it since power-on */
void FM_DebugPlatform_syncCode(uint64_t address, uint64_t bytes);
uint64_t FM_DebugPlatform_call(uint64_t address, const uint64_t arguments[8]);

/* SD card files, from the UI task or the worker. */
enum { FM_DEBUG_FILE_OK, FM_DEBUG_FILE_MISSING, FM_DEBUG_FILE_ERROR };
/* Read up to `bytes` from `offset`; `count` receives how many there were. */
int FM_DebugPlatform_fileRead(const char *path, uint32_t offset, void *buffer, uint32_t bytes, uint32_t *count);
/* Create or replace a whole file. */
int FM_DebugPlatform_fileWrite(const char *path, const void *buffer, uint32_t bytes);
int FM_DebugPlatform_fileDelete(const char *path);

/* The network, worker only except savedPassphrase and networkBusy. */
#define FM_DEBUG_NETWORK_NAME 32u
#define FM_DEBUG_PASSPHRASE 63u
typedef struct FM_DebugNetwork {
    uint8_t name[FM_DEBUG_NETWORK_NAME];
    uint32_t name_bytes;
    char passphrase[FM_DEBUG_PASSPHRASE + 1u]; /* empty: ask the camera for a saved one */
} FM_DebugNetwork;
/* Fill in the passphrase the camera saved for this network; 0 when found. UI task. */
int FM_DebugPlatform_savedPassphrase(FM_DebugNetwork *network);
/* A stock wireless feature is using the radio. Any task. */
int FM_DebugPlatform_networkBusy(void);
/* Join as a client of an access point, take the address its router gives (host
 * order) and accept TCP connections to `port` from the same subnet only. 0, or a
 * small positive step number that failed. It gives up when `unwanted` says so, and
 * from then on, also after it has returned, no command to Linux begins. */
int FM_DebugPlatform_networkUp(const FM_DebugNetwork *network, uint16_t port, int (*unwanted)(void),
                               uint32_t *address);
/* Still joined with an address. */
int FM_DebugPlatform_networkAlive(void);
/* Leave, and give back whatever networkUp took, also after it failed. What is still held, as
 * a sum of these: while a stock feature has the radio, or because something did not end. Call it
 * again then; until it returns 0 networkUp refuses. Once `stop` says so it begins nothing more,
 * and the rest stays as it is. */
enum { FM_DEBUG_HELD_PROCESSES = 1, FM_DEBUG_HELD_RULE = 2, FM_DEBUG_HELD_DRIVER = 4, FM_DEBUG_HELD_POWER = 8 };
int FM_DebugPlatform_networkDown(int (*stop)(void));
/* One Linux command; `out` receives its bounded, terminated output. 0 when it ran. */
int FM_DebugPlatform_shell(const char *command, char *out, uint32_t bytes);
int FM_DebugPlatform_urandom(uint8_t out[32]);

/* TCP. A socket is a nonnegative number. */
enum { FM_DEBUG_SOCKET_WAIT = -1, FM_DEBUG_SOCKET_CLOSED = -2 };
int FM_DebugPlatform_listen(uint16_t port);
int FM_DebugPlatform_accept(int listener, uint32_t milliseconds);
int FM_DebugPlatform_receive(int socket, void *data, uint32_t bytes, uint32_t milliseconds);
int FM_DebugPlatform_send(int socket, const void *data, uint32_t bytes, uint32_t milliseconds);
void FM_DebugPlatform_closeSocket(int socket);

/* Power off with a wake-up `seconds` from now; 0 when requested. */
int FM_DebugPlatform_restart(uint32_t seconds);
#endif
