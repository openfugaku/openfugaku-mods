#include <stdbool.h>
#include <stdint.h>

#define FM_PROJECTION_Q_SETTINGS_PROVIDER
#include "fm_action.h"
#include "fm_critical_sections.h"
#include "fm_q_tiles_settings.h"
#include "fm_xp5_q_tiles.h"
#include "fm_event.h"
#include "x70_json.h"
#include "x70_settings.h"

enum {
    Q_MAX_BANKS = FM_PROJECTION_Q_BANKS,
    Q_MAX_TILES = FM_PROJECTION_Q_TILES_MAX,
    NAME_CHARS = 32,
    /* Every tile of every bank can hold an assignment: the document, its
     * parse and the tables below all hold that many. */
    MAX_SAVED_ENTRIES = Q_MAX_BANKS * Q_MAX_TILES,
    /* "b:tt":"name", with the name at its longest */
    ENTRY_CHARS = 7 + (NAME_CHARS - 1 + 2) + 1,
};
_Static_assert(Q_MAX_TILES <= 16, "dirty holds one bit per tile of a bank");

static char settings_buffer[2 + MAX_SAVED_ENTRIES * ENTRY_CHARS + 1];
/* The settings worker decodes and encodes; the UI task assigns and syncs.
 * names_lock covers the three tables below, one tile at a time. */
static FM_CriticalLock names_lock;
static char loaded_names[Q_MAX_BANKS][Q_MAX_TILES][NAME_CHARS];
static char saved_names[Q_MAX_BANKS][Q_MAX_TILES][NAME_CHARS];
static volatile int loaded_pending;
static unsigned short dirty[Q_MAX_BANKS];   /* tiles changed since the last decode */

static unsigned int q_tile_count(void)
{
    return FM_Projection_qTileCount <= Q_MAX_TILES ? FM_Projection_qTileCount : Q_MAX_TILES;
}

static bool same_text(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void copy_name(char *dst, const char *src)
{
    unsigned int i;
    for (i = 0; i < NAME_CHARS - 1 && src[i]; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

static int parse_key(const char *key, unsigned int *bank_out, unsigned int *tile_out)
{
    if (key[0] < '0' || key[0] >= '0' + Q_MAX_BANKS || key[1] != ':')
        return -1;
    unsigned int tile = 0;
    if (key[2] < '0' || key[2] > '9')
        return -1;
    for (unsigned int i = 2; key[i]; ++i) {
        if (key[i] < '0' || key[i] > '9')
            return -1;
        tile = tile * 10u + (unsigned int)(key[i] - '0');
        if (tile >= q_tile_count())
            return -1;
    }
    *bank_out = (unsigned int)(key[0] - '0');
    *tile_out = tile;
    return 0;
}

static void format_key(unsigned int bank, unsigned int tile, char *out)
{
    out[0] = (char)('0' + bank);
    out[1] = ':';
    if (tile >= 10u) {
        out[2] = (char)('0' + tile / 10u);
        out[3] = (char)('0' + tile % 10u);
        out[4] = '\0';
    } else {
        out[2] = (char)('0' + tile);
        out[3] = '\0';
    }
}

static int action_index_by_name(const char *name)
{
    for (unsigned int i = 0; i < FM_Projection_qActionCount; ++i) {
        struct FM_Action action;
        if (FM_Action_get(FM_Projection_qActions[i], &action) != FM_Result_DONE)
            continue;
        if (action.name && same_text(action.name, name))
            return (int)i;
    }
    return -1;
}

static int decode(const char *text, int length)
{
    static jsmntok_t tokens[1 + 2 * MAX_SAVED_ENTRIES];
    static char fresh[Q_MAX_BANKS][Q_MAX_TILES][NAME_CHARS];
    struct x70_json json;
    char key[8], value[NAME_CHARS];

    if (x70_json_parse(&json, text, length, tokens, (int)(sizeof tokens / sizeof tokens[0])) < 0 ||
        tokens[0].type != JSMN_OBJECT)
        return -22;

    for (unsigned int b = 0; b < Q_MAX_BANKS; ++b)
        for (unsigned int t = 0; t < Q_MAX_TILES; ++t)
            fresh[b][t][0] = '\0';

    for (int k = 0, tok = 1; k < tokens[0].size; ++k, tok = x70_json_next(&json, tok + 1)) {
        unsigned int bank = 0, tile = 0;
        if (x70_json_string(&json, tok, key, sizeof key) < 0 ||
            parse_key(key, &bank, &tile) != 0 ||
            tokens[tok + 1].type != JSMN_STRING ||
            fresh[bank][tile][0] != '\0' ||
            x70_json_string(&json, tok + 1, value, sizeof value) < 0 ||
            value[0] == '\0')
            return -22;
        copy_name(fresh[bank][tile], value);
    }

    for (unsigned int b = 0; b < Q_MAX_BANKS; ++b) {
        for (unsigned int t = 0; t < Q_MAX_TILES; ++t) {
            const FM_CriticalToken token = FM_Critical_lock(&names_lock);
            if (dirty[b] & (1u << t)) {
                copy_name(loaded_names[b][t], saved_names[b][t]);
                dirty[b] &= (unsigned short)~(1u << t);
            } else {
                copy_name(loaded_names[b][t], fresh[b][t]);
                copy_name(saved_names[b][t], fresh[b][t]);
            }
            FM_Critical_unlock(&names_lock, token);
        }
    }
    __atomic_store_n(&loaded_pending, 1, __ATOMIC_RELEASE);
    return 1;
}

static int encode(struct x70_json_writer *w)
{
    char key[8], name[NAME_CHARS];
    bool first = true;
    x70_json_text(w, "{");
    for (unsigned int b = 0; b < Q_MAX_BANKS; ++b) {
        for (unsigned int t = 0; t < Q_MAX_TILES; ++t) {
            const FM_CriticalToken token = FM_Critical_lock(&names_lock);
            copy_name(name, saved_names[b][t]);
            FM_Critical_unlock(&names_lock, token);
            if (name[0] == '\0')
                continue;
            if (!first)
                x70_json_text(w, ",");
            first = false;
            format_key(b, t, key);
            x70_json_quote(w, key, sizeof key);
            x70_json_text(w, ":");
            x70_json_quote(w, name, NAME_CHARS);
        }
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

static FM_NATIVE_SETTINGS_SHARED struct x70_settings_file xp5_q_tiles_settings =
    X70_SETTINGS_SECTION(FM_Q_TILES_SETTINGS_SECTION, decode, encode, settings_buffer, sizeof settings_buffer, 0);

void FM_Projection_qTilesSync(void)
{
    if (!__atomic_exchange_n(&loaded_pending, 0, __ATOMIC_ACQUIRE))
        return;
    unsigned int tiles = q_tile_count();
    for (unsigned int b = 0; b < Q_MAX_BANKS; ++b) {
        for (unsigned int t = 0; t < tiles; ++t) {
            char name[NAME_CHARS];
            const FM_CriticalToken token = FM_Critical_lock(&names_lock);
            const bool changed = dirty[b] & (1u << t);
            copy_name(name, loaded_names[b][t]);
            FM_Critical_unlock(&names_lock, token);
            if (changed)
                continue;
            if (name[0] == '\0') {
                (void)FM_Projection_qTileAssign(b, t, 0);
                continue;
            }
            int slot = action_index_by_name(name);
            (void)FM_Projection_qTileAssign(b, t, slot >= 0 ? FM_Projection_qActions[slot] : 0);
        }
    }
}

void FM_Projection_qTilesChanged(void)
{
    unsigned int tiles = q_tile_count();
    for (unsigned int b = 0; b < Q_MAX_BANKS; ++b) {
        for (unsigned int t = 0; t < tiles; ++t) {
            FM_ActionId id = FM_Projection_qTile(b, t);
            char now[NAME_CHARS];
            FM_CriticalToken token = FM_Critical_lock(&names_lock);
            copy_name(now, saved_names[b][t]);
            FM_Critical_unlock(&names_lock, token);
            if (id != 0 && id != FM_ACTION_NONE) {
                struct FM_Action action;
                if (FM_Action_get(id, &action) == FM_Result_DONE && action.name)
                    copy_name(now, action.name);
            } else if (now[0] != '\0' && action_index_by_name(now) >= 0) {
                now[0] = '\0';
            }
            token = FM_Critical_lock(&names_lock);
            if (!same_text(now, saved_names[b][t])) {
                copy_name(saved_names[b][t], now);
                /* A change made before the document loaded wins over it. */
                dirty[b] |= (unsigned short)(1u << t);
            }
            FM_Critical_unlock(&names_lock, token);
        }
    }
    FM_NativeSettingsRequestSave(&xp5_q_tiles_settings, 0);
}

static void start_q_tiles_settings(void)
{
    (void)x70_settings_start(&xp5_q_tiles_settings, 300);
}
FM_ON(FM_BootBackground, start_q_tiles_settings);
