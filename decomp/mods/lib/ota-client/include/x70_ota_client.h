/* One OTA update over the NuttX resolver, coreHTTP and the atomic OTA store. */
#ifndef X70_OTA_CLIENT_H
#define X70_OTA_CLIENT_H

#include <stddef.h>
#include <stdint.h>

#include "fm_corehttp.h"
#include "x70_ota_store.h"

#define X70_OTA_CLIENT_RELEASE_SIZE 8192
#define X70_OTA_CLIENT_FILES 32
#define X70_OTA_CLIENT_PATH_SIZE 128
#define X70_OTA_CLIENT_VERSION_SIZE 128
#define X70_OTA_CLIENT_URL_SIZE 384
#define X70_OTA_CLIENT_ROOTS 160
#define X70_OTA_CLIENT_ENTRIES 128
#ifdef XPP_TARGET
#define X70_OTA_CLIENT_CHUNK_SIZE 32768
#else
#define X70_OTA_CLIENT_CHUNK_SIZE 4096
#endif

enum {
    X70_OTA_CLIENT_UPDATED = 1,
    X70_OTA_CLIENT_UP_TO_DATE = 2,
    X70_OTA_CLIENT_CANCELED = 3,
    X70_OTA_CLIENT_AVAILABLE = 4,
    X70_OTA_CLIENT_ERROR_ARGUMENT = -1,
    X70_OTA_CLIENT_ERROR_RESOLVE = -2,
    X70_OTA_CLIENT_ERROR_NETWORK = -3,
    X70_OTA_CLIENT_ERROR_HTTP = -4,
    X70_OTA_CLIENT_ERROR_FORMAT = -5,
    X70_OTA_CLIENT_ERROR_SPACE = -6,
    X70_OTA_CLIENT_ERROR_STORE = -7,
    X70_OTA_CLIENT_ERROR_HASH = -8,
    X70_OTA_CLIENT_ERROR_SIZE = -9,
    X70_OTA_CLIENT_ERROR_INCOMPLETE = -10,
    X70_OTA_CLIENT_ERROR_PROTOCOL = -11,
    X70_OTA_CLIENT_ERROR_MEMORY = -12
};

enum x70_ota_client_phase {
    X70_OTA_CLIENT_PHASE_CHECK = 0,
    X70_OTA_CLIENT_PHASE_SWEEP = 1,
    X70_OTA_CLIENT_PHASE_DOWNLOAD = 2,
    X70_OTA_CLIENT_PHASE_COMMIT = 3,
    X70_OTA_CLIENT_PHASE_DONE = 4
};

struct x70_ota_client_progress {
    int phase;
    const char *path;
    uint32_t completed;
    uint32_t total;
    unsigned int index;
    unsigned int count;
    unsigned int removed;
    int gen;
    int slot;
};

/* Return zero to continue, nonzero to cancel. A canceled download keeps its
 * partial file for the next run. */
typedef int (*x70_ota_client_progress_cb)(void *context,
                                          const struct x70_ota_client_progress *progress);

struct x70_ota_client_config {
    struct x70_ota_store *store;
    FmHttpsClient *https;
    const char *host;
    unsigned int port;
    x70_ota_client_progress_cb progress;
    void *progress_context;
    /* Set if native directory enumeration cannot establish every live root. */
    int preserve_store;
    /* The generation of the release this camera runs, or -1 if unknown. */
    int running_gen;
};

struct x70_ota_client_file {
    char path[X70_OTA_CLIENT_PATH_SIZE];
    char hash[X70_OTA_HASH_SIZE];
    unsigned char digest[32];
    uint32_t size;
    uint32_t done;
    uint8_t present;
};

struct x70_ota_client_workspace {
    int release_length;
    ota_release_manifest_t release_manifest;
    struct x70_ota_client_file files[X70_OTA_CLIENT_FILES];
    unsigned int file_count;
    struct x70_ota_manifest manifest[2];
    struct x70_ota_file_entry pending[X70_OTA_CLIENT_FILES];
    /* Each phase uses this scratch space to completion. The parsed release,
     * file progress and installed manifests survive through the commit. */
    union {
        char release[X70_OTA_CLIENT_RELEASE_SIZE];
        struct {
            struct x70_ota_manifest manifest;
            struct x70_ota_dirent entries[X70_OTA_CLIENT_ENTRIES];
            struct x70_ota_root roots[X70_OTA_CLIENT_ROOTS];
        } sweep;
        unsigned char chunk[X70_OTA_CLIENT_CHUNK_SIZE];
        char manifest_text[X70_OTA_MANIFEST_SIZE];    /* and STATE.JSN */
    } scratch;
    int checked;
};

struct x70_ota_client_result {
    int status;
    int error;
    int gen;
    int slot;
    unsigned int downloaded;
    unsigned int reused;
    unsigned int removed;
    unsigned int file_count;
    unsigned int missing_files;
    uint32_t missing_bytes;
    char version[X70_OTA_CLIENT_VERSION_SIZE];
    char previous_version[X70_OTA_CLIENT_VERSION_SIZE];
};

const char *x70_ota_client_status_string(int status);

/* Fetch and compare latest.json, then inspect complete and partial store files
 * without changing the store. AVAILABLE means download can proceed. */
int x70_ota_client_check(const struct x70_ota_client_config *config,
                         struct x70_ota_client_workspace *workspace,
                         struct x70_ota_client_result *result);

/* Prepare the latest release for immediate download. An available release's
 * complete blobs are size-checked here and hashed during download, before
 * any slot is published. An up-to-date result still verifies the blobs. */
int x70_ota_client_prepare_download(const struct x70_ota_client_config *config,
                                    struct x70_ota_client_workspace *workspace,
                                    struct x70_ota_client_result *result);

/* Download and commit the release retained by a successful check. */
int x70_ota_client_download(const struct x70_ota_client_config *config,
                            struct x70_ota_client_workspace *workspace,
                            struct x70_ota_client_result *result);

#endif /* X70_OTA_CLIENT_H */
