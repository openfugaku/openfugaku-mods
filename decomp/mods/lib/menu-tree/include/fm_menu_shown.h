#ifndef FM_MENU_SHOWN_H
#define FM_MENU_SHOWN_H

#include "fm_event.h"
#include "fm_menu.h"

/* What shows the tree. A camera whose own menu reports its pages uses STOCK. */
enum FM_MenuPresenter {
    FM_MenuPresenter_FOCAL,
    FM_MenuPresenter_STOCK,
    FM_MenuPresenter_COUNT
};

/* A page is up in place of another: page to page, BACK, open, close and a
 * hand-off to a screen of the camera's own. `from` is FM_MENU_NONE on opening
 * and `to` is FM_MENU_NONE on closing. `from` is the page that was shown, so
 * a link that has changed its target since still closes the page it opened. */
struct FM_MenuShown {
    enum FM_MenuPresenter presenter;
    unsigned int session;        /* counts each time the presenter opened */
    FM_MenuId from, to;
    FM_MenuRevision revision;    /* what `to` was read in */
};
FM_EVENT(FM_MenuShown, FM_EVENT_TASK, "none", 0, 0);

/* The presenter's report, on its own task, of the page it is showing now
 * (FM_MENU_NONE: none). Reporting the same page again, or refusing to open
 * one, publishes nothing. FM_Menu_enter and FM_Menu_leave are separate: they
 * prepare a page before anything is shown. */
void FM_Menu_shown(enum FM_MenuPresenter presenter, FM_MenuId page);

#endif
