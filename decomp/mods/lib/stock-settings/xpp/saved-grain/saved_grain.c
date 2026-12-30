/* A saved film-grain strength becomes the camera's own GRAIN EFFECT, once.
 *
 * film-grain used to run on these bodies too and saved its strength in SETTINGS.JSN, section "grain", with the
 * camera's own GRAIN EFFECT held OFF. They now use only their own (film-grain/tests/test_native_grain.py). The first
 * boot that finds a saved WEAK or STRONG while the camera's setting is OFF applies it to the camera; the section is
 * then emptied, so a later choice in the camera's menu is never overwritten. AUTO has no equal here and becomes OFF.
 * Which value is "the camera's setting" is the wiring's choice: by-profile or in-use (include/fm_saved_grain_store.h).
 * The saved SIZE is dropped: no body here has a proved size value to write it to. */
#include "x70mod.h"
#include "include/fm_saved_grain_store.h"
#include "x70_json.h"
#include "x70_settings.h"
#include <string.h>

int x70_menu_post(void (*callback)(void));
extern const unsigned int *const setp_conv_tables[];

/* The fourth word of a row of the setting's conversion table: 1 OFF, 2 WEAK, 3 STRONG. */
enum { NATIVE_OFF = 1, NATIVE_WEAK = 2, NATIVE_STRONG = 3, NATIVE_ROWS = 16 };

static volatile unsigned int saved;      /* the strength to hand over, 0 for none */
volatile unsigned int FM_SavedGrain_handedOver;    /* the strength the camera took this boot (checks) */
static char buffer[96];

static int native_key(unsigned int value)
{
    const unsigned int *row = setp_conv_tables[XPP_SETP_GRAIN];
    for (int key = 0; row && key < NATIVE_ROWS; ++key, row += 4) {
        if (row[0] == 0xffff && row[1] == 0xffff && row[2] == 0xffff && row[3] == 0xffff)
            break;
        if (row[3] == value)
            return key;
    }
    return -1;
}

static void hand_over(void);

static int decode(const char *text, int length)
{
    jsmntok_t tokens[9];
    struct x70_json json;
    char value[8];
    int at;
    unsigned int found = 0;
    if (x70_json_parse(&json, text, length, tokens, 9) || tokens[0].type != JSMN_OBJECT)
        return -22;
    at = x70_json_find(&json, 0, "roughness");
    if (at >= 0 && x70_json_string(&json, at, value, sizeof value) >= 0)
        found = !strcmp(value, "weak") ? NATIVE_WEAK : !strcmp(value, "strong") ? NATIVE_STRONG : 0;
    saved = found;
    if (found && x70_menu_post(hand_over) < 0)
        return -16;                      /* the UI queue is full: read the section again */
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{}");
    return writer->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file FM_SavedGrain_settings =
    X70_SETTINGS_SECTION("grain", decode, encode, buffer, sizeof buffer, 0);
XPP_SETTINGS_FILE(FM_SavedGrain_settings);

/* UI task, where stock applies its settings. */
static void hand_over(void)
{
    unsigned int value = saved;
    int off = native_key(NATIVE_OFF), key = native_key(value);
    saved = 0;
    if (!value || off < 0 || key < 0)
        return;
    if (FM_SavedGrainStore_holds((unsigned int)off)) {
        FM_SavedGrainStore_set((unsigned int)key);
        if (!FM_SavedGrainStore_holds((unsigned int)key))
            return;                      /* not taken: the section stays for the next boot */
        FM_SavedGrain_handedOver = value;
    }
    FM_NativeSettingsRequestSave(&FM_SavedGrain_settings, 0);
}
