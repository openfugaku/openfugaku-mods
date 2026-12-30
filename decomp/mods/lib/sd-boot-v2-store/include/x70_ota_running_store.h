/* The release store of a running camera.
 *
 * The confirmation worker reaches the SD card through the camera's own
 * storage requests, where a file replace costs seconds (on EXR II two stock
 * deletes, each rebuilding the DCIM catalog). Its store therefore keeps a
 * confirmed release's healthy boot record instead of writing one per boot.
 * Every running-camera store is set up here, so no caller can leave that
 * out; tests/host.c's running_store_healthy_boot fails if such a boot
 * writes STATE.JSN.
 *
 * Declared apart from x70_ota_store.h, which the stage 2 loader includes
 * and must keep compiling to the same bytes. */
#ifndef X70_OTA_RUNNING_STORE_H
#define X70_OTA_RUNNING_STORE_H

#include "x70_ota_store.h"

void x70_ota_running_store_init(struct x70_ota_store *store,
                                const struct x70_ota_file_ops *files,
                                const struct x70_ota_sha256 *sha256,
                                const char *base, const char *firmware);

/* The generation of the release this boot runs, or -1 while unknown (before
 * sd-boot-v2-runtime read the manifests, or on a boot without a release). */
int FM_Release_runningGeneration(void);

/* The installed release this camera runs: running_gen's, or, where that is
 * unknown (-1) or no longer installed, the one the boot plan would choose. */
int x70_ota_release_current(struct x70_ota_store *store,
                            const struct x70_ota_manifest *a,
                            const struct x70_ota_manifest *b, int running_gen,
                            char *text, int capacity,
                            const struct x70_ota_manifest **selected);
/* x70_ota_manifest_commit, knowing the running release: it is never replaced
 * while neither release is confirmed. running_gen is -1 while unknown. */
int x70_ota_release_commit(struct x70_ota_store *store,
                           struct x70_ota_manifest *a, struct x70_ota_manifest *b,
                           const char *version, const char *date, const char *commit,
                           const struct x70_ota_file_entry *files, int count,
                           int running_gen, char *text, int capacity,
                           int *gen, int *slot);

#endif
