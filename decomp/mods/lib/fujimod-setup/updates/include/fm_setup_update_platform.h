#ifndef FM_SETUP_UPDATE_PLATFORM_H
#define FM_SETUP_UPDATE_PLATFORM_H

#include <stdint.h>

#define FM_SETUP_UPDATE_HOST_SIZE 254u

struct x70_ota_store;

/* Implemented by the ota-update mod's camera and settings adapters. */
int FM_Setup__update_endpoint(char *host, unsigned int capacity,
                              unsigned int *port);
uint64_t FM_Setup__update_last_checked(void);
void FM_Setup__record_update_check(uint64_t timestamp);
void FM_Setup__update_settings_loaded(void);
struct x70_ota_store *FM_Setup__update_store(void);
/* 1 once the update store abandoned a card job for the rest of the boot:
 * buffers that job may still write (the client workspace, the download
 * buffer) must neither be freed nor reused, only parked. */
int FM_Setup__update_store_failed(void);
#ifdef XPP_CARDIO_OTA_BATCH
void FM_Setup__begin_update_io(void);
void FM_Setup__end_update_io(void);
#endif
/* 0, or the negative X70_OTA_ERROR code FM_TlsRoots__read gives. */
int FM_Setup__read_root_bundle(char **pem, unsigned int *size);
void FM_Setup__free_root_bundle(char *pem);

#endif
