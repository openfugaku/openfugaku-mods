/* Run one OTA update from Wi-Fi through the OTA client.
 *
 * The mod has no UI.  x70_ota_update_start submits one update to the network
 * worker; x70_ota_update_cancel asks it to stop at its next safe point.  The
 * USB debug link can read x70_ota_update_progress for the current phase and
 * result.  One update runs at a time. */
#ifndef X70_OTA_UPDATE_H
#define X70_OTA_UPDATE_H

#include <stdint.h>

#define X70_OTA_UPDATE_HOST_DEFAULT "fujimod.com"
#define X70_OTA_UPDATE_PORT_DEFAULT 443u
#define X70_OTA_UPDATE_HOST_SIZE 254
#define X70_OTA_UPDATE_ROOT_BUNDLE "/etc/ssl/cert.pem"
/* The release identity of this build's body ("X70-110", "XT10-131"): the
 * store's FUJIMOD/SYSTEM folder and the server's /ota/<identity>/ path. The
 * resident settings.c defines it from the generated build target. */
extern const char x70_ota_update_firmware[];
#define X70_OTA_UPDATE_FIRMWARE x70_ota_update_firmware

#define X70_OTA_UPDATE_VERSION_SIZE 128
#define X70_OTA_UPDATE_PATH_SIZE 128

enum x70_ota_update_state {
    X70_OTA_UPDATE_IDLE = 0,
    X70_OTA_UPDATE_RUNNING,
    X70_OTA_UPDATE_UPDATED,
    X70_OTA_UPDATE_UP_TO_DATE,
    X70_OTA_UPDATE_CANCELED,
    X70_OTA_UPDATE_FAILED
};

enum x70_ota_update_status {
    X70_OTA_UPDATE_OK = 0,
    X70_OTA_UPDATE_ERROR_STATE = -1,
    X70_OTA_UPDATE_ERROR_WORKER = -2,
    X70_OTA_UPDATE_ERROR_POWER = -3,
    X70_OTA_UPDATE_ERROR_NETWORK = -4,
    X70_OTA_UPDATE_ERROR_STORAGE = -5,
    X70_OTA_UPDATE_ERROR_TIME = -6,
    X70_OTA_UPDATE_ERROR_NETWORKS = -7,
    X70_OTA_UPDATE_ERROR_MEMORY = -8,
    X70_OTA_UPDATE_ERROR_TLS = -9
};

/* Written by the network worker and read by the USB debug link.  state and
 * cancel are also changed by x70_ota_update_start and
 * x70_ota_update_cancel.  The fields are volatile because those readers and
 * writers are different stock tasks. */
struct x70_ota_update_progress {
    volatile int state;
    volatile int status;
    volatile int cancel;
    volatile int phase;
    volatile unsigned int completed;
    volatile unsigned int total;
    volatile unsigned int index;
    volatile unsigned int count;
    volatile unsigned int removed;
    volatile int gen;
    volatile int slot;
    volatile int client_status;
    volatile int wifi_status;
    volatile unsigned int root_bytes;
    char version[X70_OTA_UPDATE_VERSION_SIZE];
    char previous_version[X70_OTA_UPDATE_VERSION_SIZE];
    char path[X70_OTA_UPDATE_PATH_SIZE];
};

extern struct x70_ota_update_progress x70_ota_update_progress;

/* The release server: the updates section of FUJIMOD/SETTINGS.JSN
 * (settings.c), X70_OTA_UPDATE_HOST_DEFAULT:X70_OTA_UPDATE_PORT_DEFAULT when
 * the card has none.  An update uses the values it started with. */
extern char x70_ota_update_host[X70_OTA_UPDATE_HOST_SIZE];
extern unsigned int x70_ota_update_port;
/* UTC seconds of the last completed update check, 0 when never checked
 * (updates.last_checked in FUJIMOD/SETTINGS.JSN). */
extern uint64_t x70_ota_update_last_checked;
/* Record the completion time of an update check and persist updates.last_checked. */
void x70_ota_update_record_check(uint64_t timestamp);

/* The update job's steps, in order.  x70_ota_update_checkpoint(step) runs
 * on the network worker as each one begins; this mod's definition is weak
 * and does nothing, and a test build may replace it to record the steps. */
enum x70_ota_update_step {
    X70_OTA_UPDATE_STEP_JOB = 1,
    X70_OTA_UPDATE_STEP_NETWORKS,
    X70_OTA_UPDATE_STEP_WIFI_START,
    X70_OTA_UPDATE_STEP_WIFI_JOIN,
    X70_OTA_UPDATE_STEP_SERVICES,
    X70_OTA_UPDATE_STEP_CLIENT,
    X70_OTA_UPDATE_STEP_WIFI_STOP,
    X70_OTA_UPDATE_STEP_DONE
};
void x70_ota_update_checkpoint(int step);

/* Start one update.  Returns zero after the job was submitted.  The result
 * arrives in x70_ota_update_progress.state and .status. */
int x70_ota_update_start(void);

/* Ask a running update to stop.  A download keeps its partial file. */
int x70_ota_update_cancel(void);

#endif /* X70_OTA_UPDATE_H */
