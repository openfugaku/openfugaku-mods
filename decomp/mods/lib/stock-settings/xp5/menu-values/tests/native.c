/* A change by stock's own numbers (../native.c) against the check's own
 * stock (stock.c): what is refused and why, what waits, and an accepted
 * change from the command to stock's completion. */
#include <stdio.h>
#include "change.h"
#include "fm_stock_settings_native.h"
#include "stock.h"

void Check_notify(unsigned int code) { (void)code; }

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("FAIL %s\n", name);
    return condition;
}

int main(void)
{
    const struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    unsigned int token = 77, second = 0, third = 0, index;
    int ok = 1;

    Check_reset();

    /* Refused: no place for the token, a setting the body does not list, a
     * choice stock dims, a key that is no choice. Nothing reaches stock. */
    ok &= expect("no token", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, 3, 0) == FM_STOCK_SETTINGS_NATIVE_REFUSED);
    ok &= expect("not plain", FM_StockSettingsNative_apply(CHECK_NOT_PLAIN, 1, &token) == FM_STOCK_SETTINGS_NATIVE_REFUSED &&
                 token == 0 && state->native_refused_kind == 1);
    ok &= expect("not plain, with a list of its own",
                 FM_StockSettingsNative_apply(CHECK_FILM, 3, &token) == FM_STOCK_SETTINGS_NATIVE_REFUSED &&
                 state->native_refused_kind == 2);
    /* What the body lists, asked before a choice is taken. */
    ok &= expect("listed", FM_StockSettingsNative_changes(CHECK_WHITE_BALANCE) == 1 &&
                 FM_StockSettingsNative_changes(CHECK_DYNAMIC_RANGE) == 1);
    ok &= expect("not listed", FM_StockSettingsNative_changes(CHECK_NOT_PLAIN) == 0 &&
                 FM_StockSettingsNative_changes(CHECK_FILM) == 0 && FM_StockSettingsNative_changes(0) == 0);
    Check_stock.dynamic_range_held = 3;
    ok &= expect("dimmed choice", FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 3, &token) == FM_STOCK_SETTINGS_NATIVE_REFUSED &&
                 state->native_refused_held == 1);
    ok &= expect("no such choice", FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 9, &token) == FM_STOCK_SETTINGS_NATIVE_REFUSED &&
                 state->native_refused_held == 2);
    ok &= expect("nothing reached stock", Check_stock.changes == 0 && Check_stock.runs == 0 && state->native_applies == 0);

    /* Waits: another screen, or the machine at work. */
    check_screen_state = CHECK_SHOOTING + 1;
    ok &= expect("another screen", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, 3, &token) == FM_STOCK_SETTINGS_NATIVE_BUSY &&
                 token == 0 && state->refused_screen == 1 && Check_stock.changes == 0);
    check_screen_state = CHECK_SHOOTING;
    check_change_state = CHECK_WORKING;
    ok &= expect("machine at work", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, 3, &token) == FM_STOCK_SETTINGS_NATIVE_BUSY &&
                 state->refused_busy == 1 && Check_stock.changes == 0);
    check_change_state = 0;

    /* Accepted: the command with stock's numbers and the source word of an
     * asker that is not stock's menu, one run of the step, the command
     * cleared. */
    Check_stock.last_menu_screen = CHECK_QUICK_MENU;
    ok &= expect("accepted", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, 3, &token) == FM_STOCK_SETTINGS_NATIVE_ACCEPTED &&
                 token != 0);
    ok &= expect("the command", Check_stock.changes == 1 && Check_stock.pending_setting == CHECK_WHITE_BALANCE &&
                 Check_stock.pending_key == 3 && Check_stock.pending_source == CHECK_SOURCE_OTHER &&
                 Check_stock.pending_action == 0);
    ok &= expect("one run, command cleared", Check_stock.runs == 1 && Check_stock.clears == 1 && !Check_stock.has_pending);
    ok &= expect("state", state->native_applies == 1 && state->last_setting == CHECK_WHITE_BALANCE && state->last_key == 3 &&
                 state->last_run == 2 && state->last_state == CHECK_WORKING);
    ok &= expect("pending while stock works", FM_StockSettingsNative_outcome(token) == FM_STOCK_SETTINGS_NATIVE_PENDING &&
                 FM_StockSettingsNative_revision() == 0);
    ok &= expect("a second change waits", FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 2, &second) == FM_STOCK_SETTINGS_NATIVE_BUSY &&
                 second == 0);
    Check_complete();
    /* Stock's quick menu was the menu screen it showed last: the change is
     * not the menu's, so stock redraws no menu screen for it and brings
     * the shooting display up to date. */
    ok &= expect("no menu screen redrawn", Check_stock.menu_redraws == 0 && Check_stock.shooting_refreshes == 1);
    /* The revision decides the change itself and advances once. */
    ok &= expect("revision", FM_StockSettingsNative_revision() == 1 && state->committed == 1 &&
                 FM_StockSettingsNative_revision() == 1);
    ok &= expect("committed", FM_StockSettingsNative_outcome(token) == FM_STOCK_SETTINGS_NATIVE_COMMITTED &&
                 Check_stock.white_balance == 3 && state->committed == 1);
    ok &= expect("committed stays", FM_StockSettingsNative_outcome(token) == FM_STOCK_SETTINGS_NATIVE_COMMITTED &&
                 state->committed == 1);

    /* A change the camera side drops: stock shows the old key. */
    Check_stock.drop_next = 1;
    ok &= expect("accepted again", FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 2, &second) == FM_STOCK_SETTINGS_NATIVE_ACCEPTED &&
                 second != token);
    Check_complete();
    /* The next change settles the one before it. */
    ok &= expect("third", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, 5, &third) == FM_STOCK_SETTINGS_NATIVE_ACCEPTED);
    ok &= expect("a failed change advances the revision", FM_StockSettingsNative_revision() == 2);
    ok &= expect("failed", state->failed == 1 && FM_StockSettingsNative_outcome(second) == FM_STOCK_SETTINGS_NATIVE_FAILED);
    Check_complete();
    ok &= expect("third committed", FM_StockSettingsNative_outcome(third) == FM_STOCK_SETTINGS_NATIVE_COMMITTED &&
                 state->committed == 2);

    /* ISO (DYNAMIC RANGE stands in): stock's value routine answers an
     * automatic key for an AUTO profile, and the change is decided by the
     * profile's key that stock's menu shows. */
    Check_stock.iso_like = 1;
    ok &= expect("iso", FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 2, &third) == FM_STOCK_SETTINGS_NATIVE_ACCEPTED);
    Check_complete();
    ok &= expect("iso committed", FM_StockSettingsNative_outcome(third) == FM_STOCK_SETTINGS_NATIVE_COMMITTED);
    /* The movie profile stands for the key stock shows in movies. */
    check_record_mode = 0x2d;
    ok &= expect("iso shows the movie profile", FM_StockSettingsXp5_shown(CHECK_DYNAMIC_RANGE) == 1);
    /* While the camera records movies, the movie list holds: a setting of
     * the still list only is refused. */
    ok &= expect("movies: listed", FM_StockSettingsNative_changes(CHECK_WHITE_BALANCE) == 1);
    ok &= expect("movies: still only", FM_StockSettingsNative_changes(CHECK_DYNAMIC_RANGE) == 0 &&
                 FM_StockSettingsNative_apply(CHECK_DYNAMIC_RANGE, 2, &third) == FM_STOCK_SETTINGS_NATIVE_REFUSED &&
                 third == 0);
    check_record_mode = 0x2c;
    ok &= expect("another mode", FM_StockSettingsNative_changes(CHECK_DYNAMIC_RANGE) == 1);
    check_record_mode = 0;
    Check_stock.iso_like = 0;

    /* What the part must not ask for: the same command with the menu's
     * source word, as stock's own menu records it, makes stock redraw the
     * menu screen it showed last, here over the shooting display. */
    {
        const uint32_t redraws = Check_stock.menu_redraws, refreshes = Check_stock.shooting_refreshes;
        FM_StockSettingsXp5_start(CHECK_WHITE_BALANCE, 1, CHECK_SOURCE_MENU);
        Check_complete();
        ok &= expect("the menu's source redraws the last menu screen",
                     Check_stock.menu_redraws == redraws + 1 && Check_stock.shooting_refreshes == refreshes &&
                     Check_stock.white_balance == 1);
        ok &= expect("no change of the part's was the menu's",
                     redraws == 0 && refreshes == state->native_applies);
    }

    /* Tokens: none, a wrong one, and one older than the changes kept. */
    ok &= expect("no token asked", FM_StockSettingsNative_outcome(0) == FM_STOCK_SETTINGS_NATIVE_UNKNOWN);
    ok &= expect("wrong token", FM_StockSettingsNative_outcome(9999) == FM_STOCK_SETTINGS_NATIVE_UNKNOWN);
    for (index = 0; index < 4; ++index) {
        unsigned int more;
        ok &= expect("more", FM_StockSettingsNative_apply(CHECK_WHITE_BALANCE, index, &more) == FM_STOCK_SETTINGS_NATIVE_ACCEPTED);
        Check_complete();
        ok &= expect("more committed", FM_StockSettingsNative_outcome(more) == FM_STOCK_SETTINGS_NATIVE_COMMITTED);
    }
    ok &= expect("forgotten", FM_StockSettingsNative_outcome(token) == FM_STOCK_SETTINGS_NATIVE_UNKNOWN);

    if (ok)
        printf("ok native\n");
    return !ok;
}
