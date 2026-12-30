/* Both a standalone picker and the main menu can close at depth one in REC. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define FM_LOG_H
#define FM_LOG_TEXT(text, value) ((void)0)
#include "../../session.c"
#include <assert.h>

enum { MAIN_ROOT = 1, PICKER_ROOT = 2 };

FM_MenuId FM_Menu_getRootId(void) { return MAIN_ROOT; }
int Focalized_fujimodStyle(void) { return 1; }
int FM_FocalHost_failed(void) { return 0; }
int Focalized_MenuStack_depth(void) { return 1; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void) { return FOCALIZED_INPUT_SHOOTING; }
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    *out = (struct Focalized_StockState){.mode = FOCALIZED_STOCK_MODE_RECORD};
}

static const struct Focalized_NetworkPanel *network;
static struct Focalized_RootProps declared;

const struct Focalized_NetworkPanel *Focalized_networkOperationView(void) { return network; }
void Focalized_Root(struct Focalized_RootProps props) { declared = props; }

static void playback_destination_at_root(void)
{
    /* X70 1.10 on 2bb153404f3 presented PLAYBACK MENU even after EXWIFI
     * selected the single registered destination. No submenu was pushed. */
    struct Focalized_NetworkPanel panel = {
        .kind = FOCALIZED_NETWORK_PC_BACKUP,
        .page = FOCALIZED_NETWORK_PC_SAVE_DESTINATIONS,
        .destination_count = 1,
    };
    Focalized_sessionPhase = FOCALIZED_SESSION_OPEN;
    declare(&app.root);
    assert(declared.shown && !declared.reads_stock);
    network = &panel;
    declare(&app.root);
    assert(declared.reads_stock);
    panel.page = FOCALIZED_NETWORK_PC_SAVE_CONNECT;
    declare(&app.root);
    assert(declared.reads_stock);
    network = 0;
    declare(&app.root);
    assert(!declared.reads_stock);
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSED;
}

int main(void)
{
    app.side = 1;
    app.root.app = FOCALIZED_APP_MENU;
    app.root.open.root = MAIN_ROOT;
    assert(closed_menu_stays());
    playback_destination_at_root();

    /* A held Fn opens an assignment sheet. A short press opens a value
     * directly. Neither shortcut can become the warm main menu. */
    app.root.open.root = PICKER_ROOT;
    app.root.open.close_picker = 1;
    assert(!closed_menu_stays());
    app.root.open.close_picker = 0;
    assert(!closed_menu_stays());
    return 0;
}
