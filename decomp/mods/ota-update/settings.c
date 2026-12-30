/* The updates section of FUJIMOD/SETTINGS.JSN: the release server's host
 * and port, and when the last update check completed.  Defaults are omitted
 * on save; no menu row changes them. */
#include "fm_event.h"
#include "../lib/fujimod-setup/updates/include/fm_setup_update_platform.h"
#include "x70_ota_update.h"

#include <string.h>

#include "x70mod.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "../lib/settings/generated/updates.generated.h"
#include "ota_update_release.generated.h"

/* gen_release_identity.py: the identity stage 2 boots and the runtime
 * confirms. The updater's store uses it. */
const char x70_ota_update_firmware[] = OTA_UPDATE_RELEASE_IDENTITY;

typedef char updates_host_fits[sizeof(settings_updates_host_t) ==
                               X70_OTA_UPDATE_HOST_SIZE ? 1 : -1];
typedef char setup_update_host_fits[sizeof x70_ota_update_host ==
                                   FM_SETUP_UPDATE_HOST_SIZE ? 1 : -1];

X70_SHARED char x70_ota_update_host[X70_OTA_UPDATE_HOST_SIZE] =
    X70_OTA_UPDATE_HOST_DEFAULT;
X70_SHARED unsigned int x70_ota_update_port = X70_OTA_UPDATE_PORT_DEFAULT;
X70_SHARED uint64_t x70_ota_update_last_checked;

static char buffer[512];

static int decode(const char *text, int length)
{
    settings_updates_t candidate;
    if (json_parse_settings_updates_with_len(text, length, &candidate))
        return -22;
    memcpy(x70_ota_update_host, candidate.host, sizeof x70_ota_update_host);
    x70_ota_update_port = (unsigned int) candidate.port;
    x70_ota_update_last_checked = candidate.last_checked;
    FM_Setup__update_settings_loaded();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_updates_t current;
    memcpy(current.host, x70_ota_update_host, sizeof current.host);
    current.host[sizeof current.host - 1] = 0;
    current.port = x70_ota_update_port;
    current.last_checked = x70_ota_update_last_checked;
    return json_emit_settings_updates(&current, 0, writer);
}

X70_SHARED struct x70_settings_file x70_ota_update_settings =
    X70_SETTINGS_SECTION("updates", decode, encode, buffer, sizeof buffer, 0);

void x70_ota_update_record_check(uint64_t timestamp)
{
    if (timestamp == 0 || timestamp == x70_ota_update_last_checked)
        return;
    x70_ota_update_last_checked = timestamp;
    FM_NativeSettingsRequestSave(&x70_ota_update_settings, 0);
}

int FM_Setup__update_endpoint(char *host, unsigned int capacity,
                              unsigned int *port)
{
    unsigned int length = 0;
    if (!host || !capacity || !port)
        return -1;
    while (length < sizeof x70_ota_update_host &&
           x70_ota_update_host[length])
        ++length;
    if (length == sizeof x70_ota_update_host || length >= capacity)
        return -1;
    memcpy(host, x70_ota_update_host, length + 1u);
    *port = x70_ota_update_port;
    return 0;
}

uint64_t FM_Setup__update_last_checked(void)
{
    return x70_ota_update_last_checked;
}

void FM_Setup__record_update_check(uint64_t timestamp)
{
    x70_ota_update_record_check(timestamp);
}

static void initialize(void)
{
    (void) x70_settings_start(&x70_ota_update_settings, 100);
}
FM_ON(FM_BootScreenOn, initialize);
