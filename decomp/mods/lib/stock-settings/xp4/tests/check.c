#include "fm_stock_settings_xp4.h"

#include <assert.h>
#include <string.h>

/* Host checks for the XP4 platform part's row-admission gates in apply.c.
 * The full service witness against the generated X-T3 bindings stays in
 * tests/xp4_check.c; this check needs no firmware catalog and exercises the
 * apply rows directly: task admission, unresolved guards, direct setup,
 * a row no level names, publication-blocked refusal, grouped commit and
 * restore, extension ownership, and session guarding after a failed
 * publication. */

enum {
    P_SETUP = 40, P_NO_LEVEL = 50, P_SHOOTING = 60, P_RESTORE = 61,
    P_EXTENSION = 62, P_STAND_IN = 63, P_SHOOTING_PARENT = 65,
    P_UNRESOLVED = 70, P_UNRESOLVED_PARENT = 71, P_BUSY = 80,
    NO_STOCK_KEY = 0x7ffffffeu, PROPERTY_LIMIT = 0x600u,
};

volatile unsigned char menu_open;
volatile unsigned char ui_mode = 3;
static unsigned int store[PROPERTY_LIMIT];
static unsigned int task = 1;
static unsigned int writes, publishes, finishes, syncs;
static bool blocked, publish_fails;
static unsigned int corrupt_once = PROPERTY_LIMIT;

unsigned int dispatch_current_task(void) { return task; }

unsigned int setp_effective_get(unsigned int property)
{
    return property < PROPERTY_LIMIT ? store[property] : 0;
}

int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int key)
{
    (void)key;
    if (property == P_NO_LEVEL) return 0;
    if (property == P_SHOOTING || property == P_SHOOTING_PARENT ||
        property == P_UNRESOLVED || property == P_UNRESOLVED_PARENT)
        return level == 3;
    return level == 2;
}

void menu_setparam(unsigned int property, unsigned int key, unsigned int flags)
{
    (void)property;
    (void)key;
    assert(menu_open == 1 && flags == 0xf000u);
}

void setp_apply_row(unsigned int property, unsigned int key)
{
    ++writes;
    if (property == corrupt_once) {
        /* Change the stored value, then let the restore write through. */
        assert(store[property] == 2 && key == 5);
        key = 3;
        corrupt_once = PROPERTY_LIMIT;
    }
    store[property] = key;
}

void ui_exe_record(unsigned int a, unsigned int b, unsigned int c, unsigned int d, unsigned int e)
{
    assert(!a && !b && !c && !d && !e);
    ++finishes;
}

void ui_setp_publish_after_apply(void) {}

int rec_setparam(void)
{
    ++publishes;
    return publish_fails ? 1 : 0;
}

int rec_setparam_blocked(void) { return blocked; }
void input_sync_from_settings(void) { ++syncs; }

static int handled_extension(unsigned int *args)
{
    assert(args[0] == P_EXTENSION && args[1] == 5);
    return 1;
}

static int projected_extension(unsigned int *args)
{
    assert(args[0] == P_EXTENSION && args[1] == 5);
    args[0] = P_STAND_IN;
    args[1] = 1;
    return 0;
}

static void expect_refused(struct FM_Xp4SettingResult result, enum FM_SettingReason reason)
{
    assert(result.admission == FM_SETTING_REFUSED && result.reason == reason);
    assert(result.completion == FM_SETTING_PENDING);
}

int main(void)
{
    /* The UI task is task 1 on X-T3 5.11; bounds are always unresolved. */
    assert(FM_StockSettingsXp4OnUiTask());
    assert(!FM_StockSettingsXp4Unresolved(PROPERTY_LIMIT - 1, 0));
    assert(FM_StockSettingsXp4Unresolved(PROPERTY_LIMIT, 0));
    assert(!FM_StockSettingsXp4Unresolved(P_SETUP, 31));
    assert(FM_StockSettingsXp4Unresolved(P_SETUP, 32));

    struct FM_Xp4SettingRows rows = {.property = P_BUSY, .key = 1, .native_key = 1};
    task = 2;
    assert(!FM_StockSettingsXp4OnUiTask());
    expect_refused(FM_StockSettingsXp4ApplyRows(&rows), FM_SETTING_BUSY);
    assert(!writes && !publishes && !finishes);
    task = 1;

    /* A row no dependency level names is stored and committed without a
     * shooting publication; whether a choice may be taken is the caller's check. */
    rows = (struct FM_Xp4SettingRows){.property = P_NO_LEVEL, .key = 1, .native_key = 1};
    struct FM_Xp4SettingResult result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.admission == FM_SETTING_ACCEPTED && result.completion == FM_SETTING_COMMITTED &&
           result.failure == FM_SETTING_UNCHANGED);
    assert(store[P_NO_LEVEL] == 1 && writes == 1 && !publishes && finishes == 1);
    writes = publishes = finishes = 0;

    /* A shooting apply refuses before writing while REC publication is blocked. */
    rows = (struct FM_Xp4SettingRows){
        .property = P_SHOOTING, .key = 5, .native_key = 5,
        .parent_property = P_SHOOTING_PARENT, .parent_key = 3, .grouped = true,
    };
    blocked = true;
    expect_refused(FM_StockSettingsXp4ApplyRows(&rows), FM_SETTING_PUBLICATION_BLOCKED);
    assert(!writes && !finishes);
    blocked = false;

    /* Direct setup commits the requested key. */
    ui_mode = 5;
    store[P_SETUP] = 2;
    rows = (struct FM_Xp4SettingRows){.property = P_SETUP, .key = 5, .native_key = 5, .direct_setup = true};
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.admission == FM_SETTING_ACCEPTED && result.completion == FM_SETTING_COMMITTED &&
           result.failure == FM_SETTING_UNCHANGED && store[P_SETUP] == 5);

    /* A wrong setup value must be rolled back to the previous key. */
    store[P_SETUP] = 2;
    corrupt_once = P_SETUP;
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.completion == FM_SETTING_FAILED && result.failure == FM_SETTING_RESTORED);
    assert(corrupt_once == PROPERTY_LIMIT && store[P_SETUP] == 2);

    /* Setup refuses when the previous key carries no stock value. */
    store[P_SETUP] = NO_STOCK_KEY;
    expect_refused(FM_StockSettingsXp4ApplyRows(&rows), FM_SETTING_PUBLICATION_BLOCKED);
    ui_mode = 3;

    /* A grouped menu apply commits only after both rows read back, and the
     * caller's menu session is restored afterwards. */
    menu_open = 7;
    unsigned int finishes_before = finishes;
    rows = (struct FM_Xp4SettingRows){
        .property = P_SHOOTING, .key = 5, .native_key = 5,
        .parent_property = P_SHOOTING_PARENT, .parent_key = 3, .grouped = true,
    };
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.completion == FM_SETTING_COMMITTED && result.failure == FM_SETTING_UNCHANGED);
    assert(store[P_SHOOTING] == 5 && store[P_SHOOTING_PARENT] == 3);
    assert(menu_open == 7 && finishes > finishes_before);

    /* A wrong menu value must also be rolled back. */
    store[P_RESTORE] = 2;
    corrupt_once = P_RESTORE;
    rows = (struct FM_Xp4SettingRows){.property = P_RESTORE, .key = 5, .native_key = 5};
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.completion == FM_SETTING_FAILED && result.failure == FM_SETTING_RESTORED);
    assert(corrupt_once == PROPERTY_LIMIT && store[P_RESTORE] == 2);

    /* An extension owns the logical value: handled without a row write, or
     * projected onto its native stand-in. */
    unsigned int writes_before = writes;
    rows = (struct FM_Xp4SettingRows){
        .property = P_EXTENSION, .key = 5, .native_key = 5, .apply_extension = handled_extension,
    };
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.extension_owns_result && result.completion != FM_SETTING_COMMITTED);
    assert(writes == writes_before);
    rows.apply_extension = projected_extension;
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.extension_owns_result && store[P_STAND_IN] == 1);

    /* A failed REC handoff that cannot verify the restore leaves the child
     * and parent guarded for the session, so later applies refuse. */
    store[P_UNRESOLVED] = 1;
    store[P_UNRESOLVED_PARENT] = 2;
    publish_fails = true;
    rows = (struct FM_Xp4SettingRows){
        .property = P_UNRESOLVED, .key = 8, .native_key = 8,
        .parent_property = P_UNRESOLVED_PARENT, .parent_key = 9, .grouped = true,
    };
    result = FM_StockSettingsXp4ApplyRows(&rows);
    assert(result.completion == FM_SETTING_FAILED && result.failure == FM_SETTING_UNRESOLVED);
    assert(!result.extension_owns_result);
    assert(FM_StockSettingsXp4Unresolved(P_UNRESOLVED, 0) &&
           FM_StockSettingsXp4Unresolved(P_UNRESOLVED_PARENT, 0));
    expect_refused(FM_StockSettingsXp4ApplyRows(&rows), FM_SETTING_GROUP_UNRESOLVED);
    return 0;
}
