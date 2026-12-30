/* xpp_menu_rec_list: which stock lists belong to the shooting or movie menu. The switches of the body come from the
 * Python side; the lists of SET UP must stay out, and so must a number no list has. */
#include <assert.h>
#include "xpp_menu_entries.h"

int main(void)
{
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_IMAGE));
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_MOVIE));
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_AFMF));
#ifdef XPP_MENU_BKT
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_BKT));
#endif
#ifdef XPP_MENU_SHOOTING
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_SHOOTING));
#endif
#ifdef XPP_MENU_MOVIE_POSITION
    assert(xpp_menu_rec_list(XPP_MENU_SETUP_MOVIE_POSITION));
#endif
    assert(!xpp_menu_rec_list(XPP_MENU_SETUP_SAVE_DATA));
    assert(!xpp_menu_rec_list(XPP_MENU_SETUP_ROOT));
    assert(!xpp_menu_rec_list(XPP_MENU_SETUP_BUTTONS));
#ifndef XPP_MENU_BKT        /* the BKT list has SCREEN's number on a body without the card layout */
    assert(!xpp_menu_rec_list(XPP_MENU_SETUP_SCREEN));
#endif
#ifdef XPP_MENU_CONNECTION
    assert(!xpp_menu_rec_list(XPP_MENU_SETUP_CONNECTION));
#endif
    assert(!xpp_menu_rec_list(0) && !xpp_menu_rec_list(99));
    return 0;
}
