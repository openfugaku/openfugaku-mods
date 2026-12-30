/* One settings section for the owner's name and web address. */
#include <string.h>
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_settings.h"
#include "fm_owner.h"
#include "../settings/generated/owner.generated.h"

X70_SHARED static char owner_name[FM_OWNER_TEXT_MAX + 1];
X70_SHARED static char owner_url[FM_OWNER_TEXT_MAX + 1];
static char owner_buffer[256];

const char *FM_ownerName(void) { return owner_name; }
const char *FM_ownerUrl(void) { return owner_url; }

int FM_ownerTextValid(const char *text)
{
    unsigned int n = 0;
    if (!text) return 0;
    for (; text[n]; ++n)
        if (n >= FM_OWNER_TEXT_MAX || text[n] < 0x20 || text[n] > 0x7e ||
            text[n] == '"' || text[n] == '\\') return 0;
    return 1;
}

static int owner_decode(const char *text, int length)
{
    settings_owner_t next;
    if (json_parse_settings_owner_with_len(text, length, &next) ||
        !FM_ownerTextValid(next.name) || !FM_ownerTextValid(next.url)) return -22;
    strcpy(owner_name, next.name);
    strcpy(owner_url, next.url);
    return 1;
}

static int owner_encode(struct x70_json_writer *writer)
{
    settings_owner_t current;
    memset(&current, 0, sizeof current);
    strcpy(current.name, owner_name);
    strcpy(current.url, owner_url);
    return json_emit_settings_owner(&current, 0, writer);
}

X70_SHARED struct x70_settings_file FM_ownerSettings =
    X70_SETTINGS_SECTION("owner", owner_decode, owner_encode,
                         owner_buffer, sizeof owner_buffer, 0);

static int owner_set(char *field, const char *text)
{
    if (!FM_ownerTextValid(text)) return -22;
    if (!strcmp(text, field)) return 0;
    strcpy(field, text);
    FM_NativeSettingsRequestSave(&FM_ownerSettings, 0);
    return 0;
}
int FM_setOwnerName(const char *name) { return owner_set(owner_name, name); }
int FM_setOwnerUrl(const char *url) { return owner_set(owner_url, url); }

static void owner_boot(void)
{
    x70_settings_start(&FM_ownerSettings, 300);
}
FM_ON(FM_BootScreenOn, owner_boot);
