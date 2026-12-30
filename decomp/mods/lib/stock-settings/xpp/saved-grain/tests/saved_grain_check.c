/* A saved film-grain strength reaches the camera's own GRAIN EFFECT once, and never overwrites a camera choice.
 *
 * Built once with each store (c-tests.json). Both keep that with the dial at P, S, A or M; by-profile (BY_PROFILE) keeps it
 * at AUTO and at C1 too. */
#include "../saved_grain.c"
#include <assert.h>
#include <stdio.h>

/* The rows of the stock setting: 0 STRONG, 1 WEAK, 2 OFF; the first word is what a profile stores (here not the row's
 * number, so a mix-up shows). */
static const unsigned int rows[] = {7, 0, 0, 3, 8, 1, 1, 2, 9, 2, 2, 1, 0xffff, 0xffff, 0xffff, 0xffff};
const unsigned int *const setp_conv_tables[0x40] = {[XPP_SETP_GRAIN] = rows};
/* The camera as the X-S10 3.11 keeps the setting: profiles 0..3 are C1..C4, profile 4 is P, S, A and M, and the value
 * in use is the dial's profile's, or OFF where the dial's mode allows no other (AUTO, the scene positions). */
static unsigned int profile[5], dial = XPP_LIVE_PROFILE, in_use, saves;
static int only_off, queue_full, refuses;
static void (*posted)(void);
/* The settings store's copy: stock loads the settings from it before each change of its own. */
static unsigned int kept[5];

unsigned int backup_get(unsigned int property, unsigned int bank, unsigned int defaults, unsigned int which)
{
    assert(property == XPP_SETP_GRAIN && !bank && !defaults && which < 5);
    return profile[which];
}
unsigned int setp_get(unsigned int property, unsigned int bank) { return backup_get(property, bank, 0, dial); }
unsigned int backup_set_by_profile(unsigned int property, unsigned int stored, unsigned int bank, unsigned int which)
{
    assert(property == XPP_SETP_GRAIN && !bank && which < 5);
    if (refuses)
        return 0;
    profile[which] = stored;
    return 1;
}
char ui_backup_live_block[1];
int ui_backup_read(void *which)
{
    assert(which == ui_backup_live_block);
    memcpy(profile, kept, sizeof profile);
    return 0;
}
int ui_backup_write(void *which)
{
    assert(which == ui_backup_live_block);
    memcpy(kept, profile, sizeof kept);
    return 0;
}
unsigned int setp_effective_get(unsigned int property) { assert(property == XPP_SETP_GRAIN); return in_use; }
unsigned int setp_apply_row(unsigned int property, unsigned int key)
{
    assert(property == XPP_SETP_GRAIN && key < 3);
    if (refuses)
        return 0;
    memcpy(profile, kept, sizeof profile);
    profile[dial] = rows[4 * key];
    memcpy(kept, profile, sizeof kept);
    in_use = only_off ? 2 : key;
    return 0;
}
int x70_menu_post(void (*callback)(void))
{
    if (queue_full)
        return -1;
    posted = callback;
    return 0;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    assert(file == &FM_SavedGrain_settings && !ticket);
    ++saves;
}
int x70_json_parse(struct x70_json *json, const char *text, int length, jsmntok_t *tokens, int count)
{
    return FM_JsonParse(json, text, length, tokens, count, 0);
}

/* One boot with `text` saved and row `before` stored for P, S, A and M: row `after` is stored there then. */
static void boot(const char *text, unsigned int before, unsigned int after, unsigned int wanted_saves)
{
    for (unsigned int i = 0; i < 4; ++i)
        profile[i] = rows[4 * 2];                   /* C1..C4: OFF */
    profile[XPP_LIVE_PROFILE] = rows[4 * before];
    in_use = dial == XPP_LIVE_PROFILE && !only_off ? before : 2;
    saves = 0, posted = 0;
    memcpy(kept, profile, sizeof kept);
    assert(decode(text, (int)strlen(text)) == 1);
    if (posted)
        posted();
    (void)ui_backup_read(ui_backup_live_block);     /* stock's next change of a setting */
    if (profile[XPP_LIVE_PROFILE] != rows[4 * after] || saves != wanted_saves) {
        printf("%s: stored %u, %u saves\n", text, profile[XPP_LIVE_PROFILE], saves);
        assert(0);
    }
    for (unsigned int i = 0; i < 4; ++i)
        assert(profile[i] == rows[4 * 2]);          /* a custom setting is never written */
    assert(in_use == (dial == XPP_LIVE_PROFILE && !only_off ? after : 2));
}

/* The kinds of saved strength, with the dial where it is. */
static void boots(void)
{
    boot("{\"roughness\":\"weak\"}", 2, 1, 1);
    boot("{\"roughness\":\"strong\",\"size\":\"large\",\"engine\":\"x100vi\"}", 2, 0, 1);
    boot("{\"roughness\":\"strong\"}", 1, 1, 1);    /* the camera's own choice wins */
    boot("{\"roughness\":\"auto\",\"size\":\"large\"}", 2, 2, 0);
    boot("{\"roughness\":\"off\"}", 0, 0, 0);
    boot("{}", 0, 0, 0);
}

int main(void)
{
    char out[8] = "";
    struct x70_json_writer writer = X70_JSON_WRITER(out, sizeof out);
    boots();
#ifdef BY_PROFILE
    only_off = 1;                                   /* the dial at AUTO */
    boots();
    only_off = 0, dial = 0;                         /* the dial at C1 */
    boots();
    dial = XPP_LIVE_PROFILE;
#endif
    assert(!encode(&writer) && !strcmp(out, "{}"));
    refuses = 1;                                    /* a refused apply keeps the section for the next boot */
    boot("{\"roughness\":\"weak\"}", 2, 2, 0);
    refuses = 0;
    queue_full = 1;                                 /* a full UI queue reads the section again */
    assert(decode("{\"roughness\":\"weak\"}", 20) == -16);
    puts("saved grain handover: pass");
    return 0;
}
