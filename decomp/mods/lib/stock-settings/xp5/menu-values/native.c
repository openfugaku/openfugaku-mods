/* A change of a stock setting by stock's own numbers
 * (../../include/fm_stock_settings_native.h): the setting number and choice
 * key of stock's menu, handed to stock's "change a setting" command of the
 * shooting display (settings.c describes and makes the command).
 *
 * The command names a setting, a choice's key and a source word that says
 * who asks; stock's own names for the words are in its image
 * (UI_SETP_KIND_MENU, _PCSH, _REC, _PLAY, _PEER, _OTHER). Stock's own menu
 * records the command when its cursor comes to a choice of an open list,
 * with the menu's word. The machine that takes the command calls stock's
 * one routine that applies a change (it stores the value, sets the live
 * state and recomputes what depends on it), asks the camera side where
 * stock's tables say the setting needs it, and then does what the asker's
 * screen needs: for the menu's word it runs the menu's own routine, which
 * redraws the menu screen stock's menu cursor names, and that is the menu
 * screen stock showed last (its quick menu, its DRIVE menu), open or not;
 * for any other word it brings the shooting display up to date.
 *
 * A caller of this part is not stock's menu: stock's shooting display is
 * the screen beneath it. With the menu's word a change made after stock's
 * quick menu had been used left that menu's picture on the shooting
 * display (ran, emulator and camera).
 * So the change carries STOCK_SETTING_CHANGE_SOURCE_OTHER, stock's word
 * for an asker that is none of its own screens. The routine that applies
 * a change treats that word as it treats the menu's for every setting (it
 * tells apart only the PC's word and the shooting display's own,
 * STOCK_SETTING_CHANGE_SOURCE, with which PERFORMANCE and AF MODE change
 * the way a function button changes them: an emulated camera did not
 * take PERFORMANCE back with it).
 *
 * The command alone is not all stock's menu does for every setting: for
 * some the value stock shows depends on the place of stock's menu cursor
 * or on state the command does not set, or the key stock answers is no
 * choice's. So the body lists the settings for which the command alone was
 * shown to do what stock's menu does, STOCK_SETTING_CHANGE_PLAIN (and
 * STOCK_SETTING_CHANGE_PLAIN_MOVIE for the movie mode), and a change of
 * any other is refused. The list is
 * the settings an emulated camera changed to another choice and back with
 * this source word.
 *
 * Stock's own status of a choice is STOCK_MENU_AVAILABILITY(setting, key),
 * the call stock's row reader makes: 2 for a choice stock dims and 3 for
 * one it leaves out, and neither is handed on. Two things stay the
 * caller's to know, because this call takes a list's setting and not its
 * place in the menus: whether stock dims the setting's own row in its page
 * (the catalog's row status), and whether the setting belongs to the menu
 * stock shows now. A setting of the movie menu changed while the camera
 * takes stills can leave stock's machine waiting for a reply that never
 * comes (ran: ZEBRA LEVEL), and stock's display then stops answering.
 *
 * A change is committed when the machine is at rest again and stock's menu
 * shows the key for the setting. */
#include "../../include/fm_stock_settings_native.h"
#include "change.h"
#include "stock_settings_xp5_menu_values_target.generated.h"

typedef int (*availability_fn)(int setting, int key);

enum {
    CHANGES = 4,
    HELD = 2,
};

struct Change {
    unsigned int token;
    uint32_t setting, key;
    int outcome;
};

static struct Change changes[CHANGES];
static unsigned int tokens, decided;

/* The body's lists are by the camera's mode (stock's record mode word):
 * STOCK_SETTING_CHANGE_PLAIN while it takes stills and
 * STOCK_SETTING_CHANGE_PLAIN_MOVIE while it records movies, each the
 * settings a run in that mode changed and restored by the command alone
 *. A setting of
 * one menu is not changed while the camera is in the other mode. */
static int listed(const unsigned int *list, unsigned int count, uint32_t setting)
{
    unsigned int index;
    for (index = 0; index < count; ++index)
        if (list[index] == setting)
            return 1;
    return 0;
}

static int plain(uint32_t setting)
{
    if (*(const volatile uint32_t *)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_RECORD_MODE ==
        STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_RECORD_MODE_MOVIE)
        return listed(STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_PLAIN_MOVIE,
                      STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_PLAIN_MOVIE_COUNT, setting);
    return listed(STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_PLAIN,
                  STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_PLAIN_COUNT, setting);
}

/* A change whose machine is back at rest is decided by what stock shows. */
static void settle(struct Change *change)
{
    struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    if (!change->token || change->outcome != FM_STOCK_SETTINGS_NATIVE_PENDING || FM_StockSettingsXp5_changeState())
        return;
    if (FM_StockSettingsXp5_shown(change->setting) == change->key) {
        change->outcome = FM_STOCK_SETTINGS_NATIVE_COMMITTED;
        ++state->committed;
    } else {
        change->outcome = FM_STOCK_SETTINGS_NATIVE_FAILED;
        ++state->failed;
    }
    ++decided;
}

int FM_StockSettingsNative_apply(unsigned int setting, unsigned int key, unsigned int *token)
{
    struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    struct Change *change;
    unsigned int index;
    if (!token)
        return FM_STOCK_SETTINGS_NATIVE_REFUSED;
    *token = 0;
    if (!plain(setting)) {
        ++state->native_refused_kind;
        return FM_STOCK_SETTINGS_NATIVE_REFUSED;
    }
    if (((availability_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_MENU_AVAILABILITY)(
            (int)setting, (int)key) >= HELD) {
        ++state->native_refused_held;
        return FM_STOCK_SETTINGS_NATIVE_REFUSED;
    }
    if (!FM_StockSettingsXp5_shootingScreen()) {
        ++state->refused_screen;
        return FM_STOCK_SETTINGS_NATIVE_BUSY;
    }
    if (FM_StockSettingsXp5_changeState()) {
        ++state->refused_busy;
        return FM_STOCK_SETTINGS_NATIVE_BUSY;
    }
    /* The machine is at rest, so every earlier change is decided. */
    for (index = 0; index < CHANGES; ++index)
        settle(&changes[index]);
    change = &changes[tokens % CHANGES];
    *change = (struct Change){++tokens, setting, key, FM_STOCK_SETTINGS_NATIVE_PENDING};
    ++state->native_applies;
    FM_StockSettingsXp5_start(setting, key, STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_SOURCE_OTHER);
    *token = change->token;
    return FM_STOCK_SETTINGS_NATIVE_ACCEPTED;
}

int FM_StockSettingsNative_changes(unsigned int setting)
{
    return plain(setting);
}

int FM_StockSettingsNative_outcome(unsigned int token)
{
    unsigned int index;
    for (index = 0; token && index < CHANGES; ++index)
        if (changes[index].token == token) {
            settle(&changes[index]);
            return changes[index].outcome;
        }
    return FM_STOCK_SETTINGS_NATIVE_UNKNOWN;
}

unsigned int FM_StockSettingsNative_revision(void)
{
    unsigned int index;
    for (index = 0; index < CHANGES; ++index)
        settle(&changes[index]);
    return decided;
}
