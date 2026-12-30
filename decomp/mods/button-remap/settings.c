/* Button Remap persistence in FUJIMOD/SETTINGS.JSN section "button_remap":
 *   {"ae_l": "default" | "movie_rec"}
 * Missing key or empty object loads default (stock AE-L behavior). */
#include "x70mod.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "include/fm_button_remap.h"

static char remap_settings_buffer[96];
static int remap_loading;

static const char *const action_names[FM_BUTTON_REMAP_ACTION_COUNT] = {
    "default", "movie_rec",
};

static int remap_decode(const char *text, int length)
{
    jsmntok_t tokens[8];
    struct x70_json json;
    int ae_l = FM_BUTTON_REMAP_DEFAULT;
    int rc;

    if (x70_json_parse(&json, text, length, tokens, 8) || tokens[0].type != JSMN_OBJECT)
        return -22;

    rc = x70_json_enum(&json, "ae_l", action_names, FM_BUTTON_REMAP_ACTION_COUNT, &ae_l);
    if (rc < 0) return -22;
    if (rc == 0) ae_l = FM_BUTTON_REMAP_DEFAULT;

    remap_loading = 1;
    FM_ButtonRemap_setAeLock((unsigned int)ae_l);
    remap_loading = 0;
    return 1;
}

static int remap_encode(struct x70_json_writer *w)
{
    unsigned int ae_l = FM_ButtonRemap_aeLock();
    if (ae_l == FM_BUTTON_REMAP_MOVIE_REC) {
        x70_json_text(w, "{\"ae_l\":\"movie_rec\"}");
    } else {
        x70_json_text(w, "{}");
    }
    return w->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file fm_button_remap_settings =
    X70_SETTINGS_SECTION("button_remap", remap_decode, remap_encode,
                         remap_settings_buffer, sizeof remap_settings_buffer, 0);
XPP_SETTINGS_FILE(fm_button_remap_settings);

void FM_ButtonRemap_settingsChanged(void)
{
    if (!remap_loading) FM_NativeSettingsRequestSave(&fm_button_remap_settings, 0);
}
