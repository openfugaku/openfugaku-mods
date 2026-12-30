#ifndef RAW_CROP_PATH_H
#define RAW_CROP_PATH_H

/* The folder lib/cardio takes (relative to the drive root) and the sidecar's
 * 8.3 name, from the capture name record_process_capture_dimensions builds
 * ("X:\\DCIM\\NNNSSSSS\\DSCFnnnn.RAF"; the drive is optional). No stock
 * data, so tests/path_check.c runs this file on the host. */
int raw_crop_split(const char *path, char *folder, int folder_capacity, char *name);

#endif
