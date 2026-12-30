/* The updates extension: FUJIMOD SET-UP's Wi-Fi, update check and download
 * jobs (lib/fujimod-setup/updates and the ota-update flow), loaded from the
 * SD card while the Wi-Fi or update screens are open
 * (lib/extension/DESIGN.md, "The updater as the first extension").
 *
 * ota-update's resident part defines the FM_Setup_* jobs of fm_setup.h: each
 * acquires the extension, and calls through this table once it is loaded. */
#ifndef FM_SETUP_UPDATES_H
#define FM_SETUP_UPDATES_H

#include <string.h>

#include "fm_extension.h"
#include "fm_setup.h"

struct FM_UpdatesExtension {
    int (*scan)(void);
    int (*join)(const char *ssid, const char *password);
    int (*askPassword)(const char *ssid);
    int (*check)(void);
    int (*download)(void);
    int (*cancel)(void);
    int (*restart)(void);
    /* Sets now, build_days and last_checked from the network clock. */
    void (*refreshClock)(struct FM_SetupState *state);
};

static inline const struct FM_UpdatesExtension *FM_Extension_updates(void)
{
    return (const struct FM_UpdatesExtension *)FM_Extension_exports(FM_EXTENSION_UPDATES);
}

#endif
