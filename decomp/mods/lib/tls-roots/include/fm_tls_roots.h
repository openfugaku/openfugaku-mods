/* The trust bundle of the release that is running, from its file manifest.
 *
 * A release publishes the bundle as one content-addressed store file, and the
 * newer of the two system manifests lists it by path and hash. Every feature
 * that makes TLS connections reads the same bytes the same way, so the reader
 * lives here and a mod supplies only its store and its firmware's path. */
#ifndef FM_TLS_ROOTS_H
#define FM_TLS_ROOTS_H

#include "x70_ota_store.h"

/* The bundle path every FujiMod release pins. A library that reads the bundle
 * declares this path in its release_files so a build ships the file. */
#define FM_TLS_ROOTS_PATH "/etc/ssl/cert.pem"

/* Read the bundle `release_path` names in the store's newer manifest into a
 * NUL-terminated buffer. *pem and *size receive the block and its byte count,
 * with the terminator outside the count. Returns 0, or a negative
 * X70_OTA_ERROR code: STATE when neither manifest holds a release, MISSING
 * when the release's manifest does not list the path, INCOMPLETE when the
 * store does not hold the listed file, SIZE when the file is too large or
 * shorter than its manifest says, SPACE when the block cannot be allocated. */
int FM_TlsRoots__read(struct x70_ota_store *store, const char *release_path,
                      char **pem, unsigned int *size);

/* Release a buffer FM_TlsRoots__read returned. */
void FM_TlsRoots__free(char *pem);

#endif
