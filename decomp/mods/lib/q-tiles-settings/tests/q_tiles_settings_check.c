#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fm_action.h"
#include "fm_critical_sections.h"
#include "fm_xp5_q_tiles.h"
#include "x70_json.h"
#include "x70_settings.h"

/* Stubs for FM_Action and settings runtime. */
FM_ActionId FM_Projection_qActions[FM_PROJECTION_Q_ACTIONS_MAX];
unsigned int FM_Projection_qActionCount;
const unsigned int FM_Projection_qTileCount = 16;
static FM_ActionId tiles[FM_PROJECTION_Q_BANKS][FM_PROJECTION_Q_TILES_MAX];

FM_ActionId FM_Projection_qTile(unsigned int bank, unsigned int tile)
{
    return bank < FM_PROJECTION_Q_BANKS && tile < FM_PROJECTION_Q_TILES_MAX ? tiles[bank][tile] : 0;
}

bool FM_Projection_qTileAssign(unsigned int bank, unsigned int tile, FM_ActionId action)
{
    if (bank >= FM_PROJECTION_Q_BANKS || tile >= FM_PROJECTION_Q_TILES_MAX)
        return false;
    tiles[bank][tile] = action;
    return true;
}

static const char *const action_names[2] = {"projection_q", "surround_view"};
static const FM_ActionId action_ids[2] = {0x3000u, 0x3001u};

enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out)
{
    for (unsigned int i = 0; i < 2; ++i) {
        if (action_ids[i] == id) {
            memset(out, 0, sizeof *out);
            out->name = action_names[i];
            return FM_Result_DONE;
        }
    }
    return FM_Result_REJECTED;
}

static struct x70_settings_file *registered_file;
static int save_requests;

int x70_settings_start(struct x70_settings_file *file, int period)
{
    (void)period;
    registered_file = file;
    return 0;
}

void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)ticket;
    assert(file == registered_file);
    ++save_requests;
}

int x70_json_parse(struct x70_json *doc, const char *text, int length, jsmntok_t *tokens, int count)
{
    jsmn_parser parser;
    jsmn_init(&parser);
    int parsed = jsmn_parse(&parser, text, (size_t)length, tokens, (unsigned int)count);
    if (parsed < 0)
        return -22;
    doc->text = text;
    doc->length = length;
    doc->tokens = tokens;
    doc->count = parsed;
    return 0;
}

/* The lock: never taken twice, always released. */
static int lock_depth;

FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock)
{
    assert(!lock->word && lock_depth == 0);
    lock->word = 1;
    ++lock_depth;
    return 7;
}

void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token)
{
    assert(lock->word && token == 7);
    lock->word = 0;
    --lock_depth;
}

#include "../q_tiles_settings.c"

int main(void)
{
    FM_Projection_qActions[0] = action_ids[0];
    FM_Projection_qActions[1] = action_ids[1];
    FM_Projection_qActionCount = 2;

    start_q_tiles_settings();
    assert(registered_file == &xp5_q_tiles_settings);

    const char *input = "{\"0:6\":\"projection_q\",\"1:15\":\"surround_view\",\"2:0\":\"unknown_mod\"}";
    assert(decode(input, (int)strlen(input)) == 1);
    FM_Projection_qTilesSync();
    assert(FM_Projection_qTile(0, 6) == action_ids[0]);
    assert(FM_Projection_qTile(1, 15) == action_ids[1]);
    assert(FM_Projection_qTile(2, 0) == 0);

    /* Clearing 1:15 removes surround_view, while 2:0 (unknown mod) is preserved. */
    assert(FM_Projection_qTileAssign(1, 15, 0));
    FM_Projection_qTilesChanged();
    assert(save_requests == 1);

    char out[256] = {0};
    struct x70_json_writer writer = X70_JSON_WRITER(out, (int)sizeof out);
    assert(encode(&writer) == 0);
    assert(strcmp(out, "{\"0:6\":\"projection_q\",\"2:0\":\"unknown_mod\"}") == 0);

    /* Invalid key or out-of-range tile is rejected without mutating live tiles. */
    assert(decode("{\"8:0\":\"projection_q\"}", 22) == -22);
    assert(decode("{\"0:16\":\"projection_q\"}", 23) == -22);
    assert(FM_Projection_qTile(0, 6) == action_ids[0]);

    /* An assignment made before the document loads survives the load. */
    assert(FM_Projection_qTileAssign(3, 1, action_ids[1]));
    FM_Projection_qTilesChanged();
    assert(decode("{}", 2) == 1);
    FM_Projection_qTilesSync();
    assert(FM_Projection_qTile(3, 1) == action_ids[1]);
    char again[256] = {0};
    struct x70_json_writer second = X70_JSON_WRITER(again, (int)sizeof again);
    assert(encode(&second) == 0);
    assert(strstr(again, "\"3:1\":\"surround_view\"") != 0);

    /* An assignment made after the load, before its sync is applied, is kept. */
    assert(decode("{}", 2) == 1);
    assert(FM_Projection_qTileAssign(5, 2, action_ids[0]));
    FM_Projection_qTilesChanged();
    FM_Projection_qTilesSync();
    assert(FM_Projection_qTile(5, 2) == action_ids[0]);

    /* Every tile of every bank assigned: the document fits its buffer and loads again. */
    for (unsigned int b = 0; b < FM_PROJECTION_Q_BANKS; ++b)
        for (unsigned int t = 0; t < FM_PROJECTION_Q_TILES_MAX; ++t)
            assert(FM_Projection_qTileAssign(b, t, action_ids[1]));
    FM_Projection_qTilesChanged();
    static char full[sizeof settings_buffer];
    struct x70_json_writer all = X70_JSON_WRITER(full, (int)sizeof full);
    assert(encode(&all) == 0);
    for (unsigned int b = 0; b < FM_PROJECTION_Q_BANKS; ++b)
        for (unsigned int t = 0; t < FM_PROJECTION_Q_TILES_MAX; ++t)
            assert(FM_Projection_qTileAssign(b, t, 0));
    assert(decode(full, (int)strlen(full)) == 1);
    FM_Projection_qTilesSync();
    assert(FM_Projection_qTile(0, 0) == action_ids[1] && FM_Projection_qTile(7, 15) == action_ids[1]);
    assert(lock_depth == 0);

    printf("q_tiles_settings_check: PASS\n");
    return 0;
}
