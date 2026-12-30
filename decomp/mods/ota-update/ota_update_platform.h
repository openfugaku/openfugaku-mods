/* Camera hooks the portable update flow calls.  camera_platform.c and
 * camera_card.c implement them on the X70; the host test supplies its own. */
#ifndef X70_OTA_UPDATE_PLATFORM_H
#define X70_OTA_UPDATE_PLATFORM_H

#include <stdint.h>

struct x70_ota_store;

uint32_t x70_ota_update_now_ms(void);
void x70_ota_update_delay(void);

int x70_ota_update_power_hold(void);
void x70_ota_update_power_release(void);

struct x70_ota_store *x70_ota_update_store(void);

/* Read a whole card file.  Returns its length, -2 when it is missing, or
 * another negative value on failure.  The buffer is NUL terminated.  On
 * failure the buffer may still be written by an abandoned card job: the
 * caller must keep it unused for the rest of the boot. */
int x70_ota_update_read_file(void *context, const char *path, char *buffer,
                             int capacity);

/* Resolve /etc/ssl/cert.pem through the active system manifest and read its
 * STORE file.  Returns zero with a heap buffer and its length. */
int x70_ota_update_read_root_bundle(char **pem, unsigned int *size);
void x70_ota_update_free_root_bundle(char *pem);

#endif /* X70_OTA_UPDATE_PLATFORM_H */
