/* HEALTH.JSN: lib/sd-boot-v2-health's record in the release folder, through
 * the store's file operations and the generated codec. */
#ifndef FM_BOOT_HEALTH_FILE_H
#define FM_BOOT_HEALTH_FILE_H

#include "fm_boot_health.h"

/* Every HEALTH.JSN is this many bytes: the document, spaces, a newline. One
 * size lets the runtime close a session with one write over the file in
 * place (x70_cardio_store_overwrite), never a delete. */
#define FM_BOOT_HEALTH_RECORD_SIZE 96
/* Room for reading HEALTH.JSN; a longer file is not one of ours. */
#define FM_BOOT_HEALTH_TEXT_SIZE 128

/* HEALTH.JSN's text. parse fills a record with present 0 when the text is
 * not a valid document; format writes FM_BOOT_HEALTH_RECORD_SIZE bytes (no
 * NUL) and returns that size, or a negative value. */
void FM_BootHealth_parse(const char *text, int length, struct FM_BootHealth *health);
int FM_BootHealth_format(const struct FM_BootHealth *health, char *text, int capacity);

struct x70_ota_store;

/* FUJIMOD/SYSTEM/<folder>/HEALTH.JSN through the store's file operations,
 * recovering an interrupted replace first. A missing or torn file reads as
 * present 0 and returns 0; a read error returns the store's negative error. */
int FM_BootHealth_path(const struct x70_ota_store *store, char *path, int capacity);
int FM_BootHealth_read(struct x70_ota_store *store, struct FM_BootHealth *health);
int FM_BootHealth_write(struct x70_ota_store *store, const struct FM_BootHealth *health);

#endif
