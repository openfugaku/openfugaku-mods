#ifndef FOCALIZED_APP_H
#define FOCALIZED_APP_H

#include "focal_list_page.h"
#include "menu_model.h"
#include <stdint.h>
#include "focal_ui.h"

struct Focal_Theme;
struct Focal_Confirmation;

/* The app the root declares: the menu, or Q over stock's native controller. */
enum Focalized_AppChoice {
    FOCALIZED_APP_NONE,
    FOCALIZED_APP_MENU,
    FOCALIZED_APP_Q,
};

/* What an app that follows a native controller (Q) needs from the stock
 * driver this frame step. */
enum Focalized_AppStatus {
    FOCALIZED_APP_OPEN,   /* lay out and take input */
    FOCALIZED_APP_WAIT,   /* stock is not ready for input: keep the frame */
    FOCALIZED_APP_CLOSE,  /* stock closed its controller */
};

/* How an app leaves with a key it leaves to stock. */
enum Focalized_AppExit {
    FOCALIZED_APP_STAYS,
    FOCALIZED_APP_EXIT_STOCK_CLOSES,
    FOCALIZED_APP_EXIT_PLAYBACK,
    FOCALIZED_APP_EXIT_DISMISS,
    FOCALIZED_APP_EXIT_HANDOFF,
};

/* Where the menu opens: a place in the menu tree, as menu node ids
 * (FM_MenuId; lib/menu-tree). Other mods include this header for the
 * session's types, so it does not need the menu tree's own. */
#define FOCALIZED_OPENING_DEPTH 8
struct Focalized_AppOpening {
    /* The node the menu starts from: the tree's root, a page stock opened by
     * itself (the Q editor), or FM_MENU_NONE over stock's Q. */
    uint32_t root;
    /* The pages open under it, outermost first: the root's page to show,
     * then each page opened inside the last. */
    uint32_t path[FOCALIZED_OPENING_DEPTH];
    unsigned char depth;
    unsigned char close_picker; /* the opening picker closes the whole app */
    uint32_t row;     /* the row of the innermost page to focus, or FM_MENU_NONE */
    /* The option the row's picker opens on, or UINT32_MAX for none. */
    uint32_t option;
    /* The stock row the session opens at, for stock's own cursor: the
     * session keeps it, and the app never sees it. */
    const struct Focalized_MenuItem *selection;
    unsigned int tab_rail;
};

/* Results are delivered when they happen. The session copies what it keeps. */
struct Focalized_AppDelegate {
    void (*status)(enum Focalized_AppStatus status);
    void (*exit)(enum Focalized_AppExit exit, const struct Focalized_MenuItem *handoff);
    void (*selected)(const struct Focalized_MenuItem *item, unsigned int tab_rail);
    void (*failed)(int error);
};

#endif
