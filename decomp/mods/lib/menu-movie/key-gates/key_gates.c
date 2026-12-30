/* MOVIE SET-UP lib rows lend a stock-listed key to BACK/LEFT (key_gates.py).
 *
 * Stock BACK/LEFT in MOVIE SET-UP finish their ascent (UI machine 75 back to
 * state 0) only for a listed stock row key; on a lib row they ascend but leave
 * the machine in its MOVIE SET-UP state, and the menu never closes back to
 * REC. From the press of BACK or LEFT on a lib row until that key's release
 * (or the next press), the row's key in the binding's own children table is
 * the generated lent key, which every ascent gate lists and nothing else in
 * stock names, so stock takes its own rows' path. The ascent saves the row key
 * for MOVIE SET-UP's root; that saved key is given back with the row's. */
#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "menu_movie_key_gates.h"

extern struct x70_menu_node ui_movie_menu_node;
extern struct x70_menu_binding x70_menu_movie;

enum { KEY_LEFT = 4, KEY_BACK = 9, NOT_LENT = -1 };

X70_SHARED static int lent_row = NOT_LENT;
X70_SHARED static unsigned int lent_code;
X70_SHARED static int lent_key;

static void give_back(void)
{
    int row = READ(lent_row);
    unsigned int root = (unsigned int)ui_movie_menu_node.index_0;
    if (row == NOT_LENT) return;
    WRITE(x70_menu_movie.children[row].key, lent_key);
    if (root < X70_MENU_CURSOR_ROOTS &&
        READ(menu_cursor.saved_fd0[root]) == FUJIMOD_MOVIE_KEY_GATE_KEY)
        WRITE(menu_cursor.saved_fd0[root], (unsigned int)lent_key);
    WRITE(lent_row, NOT_LENT);
}

static int lend_key(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int row;
    (void)operation;
    if (code >= FM_INPUT_KEY_NOTIFICATION_MIN) return 0;
    if (READ(lent_row) != NOT_LENT &&
        (phase == FM_INPUT_KEY_PRESS || (phase == FM_INPUT_KEY_RELEASE && code == READ(lent_code))))
        give_back();
    if (phase != FM_INPUT_KEY_PRESS || (code != KEY_BACK && code != KEY_LEFT) ||
        !READ(menu_cursor.active_1368) || READ(menu_cursor.node_0) != &ui_movie_menu_node)
        return 0;
    row = READ(menu_cursor.start_8);
    if (!x70_menu_row_item(&ui_movie_menu_node, row)) return 0;
    WRITE(lent_key, x70_menu_movie.children[row].key);
    WRITE(lent_code, code);
    WRITE(x70_menu_movie.children[row].key, (int)FUJIMOD_MOVIE_KEY_GATE_KEY);
    WRITE(lent_row, (int)row);
    return 0;
}

static void initialize(void) { (void)FM_Input_keyFilterRegister(lend_key); }
FM_ON(FM_BootScreenOn, initialize);
