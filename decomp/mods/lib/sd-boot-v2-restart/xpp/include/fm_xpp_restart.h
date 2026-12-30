#ifndef FM_XPP_RESTART_H
#define FM_XPP_RESTART_H

struct x70_ota_store;

enum {
    FM_XPP_RESTART_UNAVAILABLE = -120,
    FM_XPP_RESTART_LOADER_CHANGED = -121,
    FM_XPP_RESTART_BUSY = -122,
    FM_XPP_RESTART_REJECTED = -123
};

/* Called by the updater's worker. The supplied buffer is owned by that
 * worker until the reads finish. Zero means stock accepted shutdown. */
int FM_XppRestart_request(const struct x70_ota_store *store, void *buffer,
                          unsigned int capacity);

#endif
