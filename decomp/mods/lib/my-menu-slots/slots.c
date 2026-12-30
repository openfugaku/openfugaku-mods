/* The MY MENU profile each of the camera's custom settings opens. A camera
 * with custom settings lists this library. A section of its own in
 * FUJIMOD/SETTINGS.JSN, so a build without it still reads the profiles:
 *
 *     "my_menu_slots": {"c1": "default", "c3": "profile-2"}
 *
 * A slot that is not listed, or whose profile is gone, uses the profile the
 * user has chosen for all of them. */
#include "fm_json.h"
#include "fm_my_menu_slots.h"
#include "x70_settings.h"
#include <string.h>

_Static_assert(FM_MY_MENU_CUSTOM_SLOTS >= 1 && FM_MY_MENU_CUSTOM_SLOTS <= 9, "a slot's key is c and one digit");

static char slot_profiles[FM_MY_MENU_CUSTOM_SLOTS][FM_MY_MENU_KEY_SIZE];
static char slots_text[FM_MY_MENU_CUSTOM_SLOTS * (FM_MY_MENU_KEY_SIZE + 8) + 8];

static int slots_decode(const char *text, int length)
{
    static jsmntok_t tokens[1 + 2 * FM_MY_MENU_CUSTOM_SLOTS];
    static char fresh[FM_MY_MENU_CUSTOM_SLOTS][FM_MY_MENU_KEY_SIZE];
    struct x70_json json;
    char key[4];
    int t = 1;
    memset(fresh, 0, sizeof fresh);
    if (FM_JsonParse(&json, text, length, tokens, (int)(sizeof tokens / sizeof tokens[0]), 0) < 0 ||
        tokens[0].type != JSMN_OBJECT) return -22;
    for (int k = 0; k < tokens[0].size; ++k, t = x70_json_next(&json, t + 1)) {
        if (x70_json_string(&json, t, key, sizeof key) < 0 || key[0] != 'c' || key[2] ||
            key[1] < '1' || key[1] >= '1' + FM_MY_MENU_CUSTOM_SLOTS ||
            tokens[t + 1].type != JSMN_STRING || fresh[key[1] - '1'][0] ||
            x70_json_string(&json, t + 1, fresh[key[1] - '1'], FM_MY_MENU_KEY_SIZE) < 0) return -22;
    }
    memcpy(slot_profiles, fresh, sizeof slot_profiles);
    return 0;
}

static int slots_encode(struct x70_json_writer *w)
{
    char key[3] = "c1";
    int first = 1;
    x70_json_text(w, "{");
    for (unsigned int slot = 0; slot < FM_MY_MENU_CUSTOM_SLOTS; ++slot) {
        if (!slot_profiles[slot][0]) continue;
        if (!first) x70_json_text(w, ",");
        first = 0;
        key[1] = (char)('1' + slot);
        x70_json_quote(w, key, sizeof key);
        x70_json_text(w, ":");
        x70_json_quote(w, slot_profiles[slot], FM_MY_MENU_KEY_SIZE);
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

FM_NATIVE_SETTINGS_SECTION(my_menu_slots_settings, EARLY_SAFE, "my_menu_slots",
                           slots_decode, slots_encode, slots_text, sizeof slots_text, 0);

/* The slot's place in the profiles, or -1. */
static int assigned(const struct FM_MyMenu *menu, unsigned int slot)
{
    if (slot < FM_MY_MENU_CUSTOM_SLOTS && slot_profiles[slot][0])
        for (int i = 0; i < menu->header.count; ++i)
            if (!strcmp(slot_profiles[slot], FM_MyMenu_string(menu, menu->profiles[i].id))) return i;
    return -1;
}

const char *FM_MyMenu_slotStep(unsigned int slot, int step)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu || slot >= FM_MY_MENU_CUSTOM_SLOTS) return NULL;
    int at = assigned(menu, slot);
    if (step) {
        /* GLOBAL, then the profiles. */
        const int choices = menu->header.count + 1;
        at = (at + 1 + step + choices) % choices - 1;
        strcpy(slot_profiles[slot], at < 0 ? "" : FM_MyMenu_string(menu, menu->profiles[at].id));
        FM_NativeSettingsRequestSave(&my_menu_slots_settings, 0);
    }
    return at < 0 ? "GLOBAL" : FM_MyMenu_string(menu, menu->profiles[at].name);
}

bool FM_MyMenu_showSlot(int slot)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    return FM_MyMenu_show(menu && slot >= 0 ? assigned(menu, (unsigned int)slot) : -1);
}
