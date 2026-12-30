/* Loadable extensions (../DESIGN.md).
 *
 * Resident side. A feature acquires its extension when it opens and releases
 * it when it closes. Loading reads the SD card on the work task; the caller
 * sees the result through FM_ExtensionChanged and FM_extensionState(), and
 * calls the extension through its typed accessor (for example
 * FM_Extension_updates() in fm_setup_updates.h), which is null unless the
 * extension is loaded. Never keep an exports pointer past the release.
 *
 * Extension side. An extension defines
 *
 *     const struct FM_UpdatesExtension fm_extension_exports = { ... };
 *     int fm_extension_init(void);   optional: 0 = running, negative = refused
 *     int fm_extension_fini(void);   optional: 0 = stopped, FM_EXTENSION_BUSY = retry
 *
 * init and fini run on the work task. fini stops every task, timer and stock
 * callback the extension started; the loader unloads only once it returns 0
 * and nothing in lib/lifetime still refers into the extension. */
#ifndef FM_EXTENSION_H
#define FM_EXTENSION_H

#include "fm_event.h"
#include "fm_extension_ids.generated.h"

#define FM_EXTENSION_BUSY 1

enum FM_ExtensionStatus {
    FM_EXTENSION_UNLOADED,
    FM_EXTENSION_LOADING,
    FM_EXTENSION_LOADED,
    FM_EXTENSION_UNLOADING,
    FM_EXTENSION_FAILED,        /* the last load failed; error says why */
};

enum FM_ExtensionError {
    FM_EXTENSION_ERROR_NO_PACK = -1,     /* this boot has no extension pack */
    FM_EXTENSION_ERROR_CARD = -2,        /* an SD card read failed */
    FM_EXTENSION_ERROR_PACK = -3,        /* the pack header or directory is invalid */
    FM_EXTENSION_ERROR_RESIDENT = -4,    /* the pack was built for another resident image */
    FM_EXTENSION_ERROR_ABSENT = -5,      /* the pack has no image for this extension */
    FM_EXTENSION_ERROR_IMAGE = -6,       /* the image is corrupt */
    FM_EXTENSION_ERROR_MEMORY = -7,      /* no spare memory large enough */
    FM_EXTENSION_ERROR_INIT = -8,        /* fm_extension_init refused */
    FM_EXTENSION_ERROR_UNSAFE = -9,      /* a safe image on the trusted path, or the reverse */
};

typedef struct FM_ExtensionState {
    unsigned int revision;
    unsigned char status[FM_EXTENSION_COUNT];   /* enum FM_ExtensionStatus */
    signed char error[FM_EXTENSION_COUNT];      /* enum FM_ExtensionError when FAILED */
} FM_ExtensionState;

/* Emitted on the work task after any extension's status changes. */
FM_STATE_EVENT(FM_ExtensionChanged, FM_EVENT_TASK, "emitter locks", 0, 0, FM_extensionState);
FM_ExtensionState FM_extensionState(void);

/* Task context. Takes a reference and starts loading if needed. 0 when
 * loading or loaded, negative when the extension id is invalid. A failed
 * extension is loaded again on the next acquire after its release. */
int FM_Extension_acquire(enum FM_Extension extension);
/* Drops a reference; at zero the extension is stopped and unloaded. */
void FM_Extension_release(enum FM_Extension extension);
/* Keeps a trusted extension in memory while nothing references it: it is loaded
 * as soon as the pack is known and nothing else uses the extension memory, and
 * a release no longer unloads it. Another trusted extension that is acquired
 * takes its place; it is loaded again afterwards. A failed load ends this until
 * the next call. Only for an extension that runs nothing between its callers'
 * acquire and release, and that accepts finding its variables as it left them. */
void FM_Extension_keepLoaded(enum FM_Extension extension);
/* The exports table, or null unless loaded. */
const void *FM_Extension_exports(enum FM_Extension extension);

/* A safe extension image is linked with no external imports and has no
 * privileged init or fini. It is loaded into an aligned spare-memory arena
 * and may run only through FM_ExtensionMpuCall (lib/extension-mpu). The
 * trusted loader path above rejects it; the safe loader rejects a trusted
 * image. */
int FM_Extension_acquireSafe(enum FM_Extension extension);
void FM_Extension_releaseSafe(enum FM_Extension extension);
/* The cached image base and the loaded bytes rounded to 32, or null unless a
 * safe image is loaded. Pass both to FM_ExtensionMpuCall. */
const void *FM_Extension_safeImage(enum FM_Extension extension, unsigned int *bytes);

/* The running release's pack, a store path such as
 * "/FUJIMOD/SYSTEM/STORE/0123ABCD.EF0"; sd-boot-v2-runtime sets it once it
 * has read the system manifests. Until then every load fails NO_PACK. A load
 * that failed and is still referenced starts again when the path arrives.
 * Setting it loads each run-once extension (FM_EXTENSION_BOOT, mod.json
 * "extension": {"boot": true}), runs its init and unloads it again. */
#define FM_EXTENSION_PACK_PATH "/lib/extensions.bin"
int FM_Extension_setPack(const char *path);
/* The pack of a card without a runtime that names it. setPack's path, whenever
 * it comes, replaces this one. */
int FM_Extension_setDefaultPack(const char *path);

#endif
