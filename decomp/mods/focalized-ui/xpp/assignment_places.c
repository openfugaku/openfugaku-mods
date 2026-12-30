/* Where each function of the Fn and Q lists stands in the assignment sheet:
 * stock's by the target's table, a mod's by the menu list and page it declares,
 * so a new mod entry finds its tab without being named here. */
#include "../assignment_tabs.h"
#include "xpp_menu_entries.h"

#ifdef XPP_FN_ASSIGNMENT_PLACES
struct place {
    unsigned char key, tab;
    const char *heading;
};
static const struct place fn_places[] = {XPP_FN_ASSIGNMENT_PLACES};
static const struct place q_places[] = {XPP_Q_ASSIGNMENT_PLACES};
static const unsigned short tab_glyphs[FOCALIZED_ASSIGNMENT_TABS] = XPP_ASSIGNMENT_TAB_GLYPHS;

unsigned int Focalized_assignmentTabGlyph(unsigned int tab)
{
    return tab < FOCALIZED_ASSIGNMENT_TABS ? tab_glyphs[tab] : 0u;
}

static int stock_place(const struct place *place, unsigned int count, uint32_t key,
                       struct Focalized_AssignmentPlace *out)
{
    for (unsigned int i = 0; i < count; ++i)
        if (place[i].key == key) {
            out->tab = place[i].tab;
            out->heading = place[i].heading;
            return 1;
        }
    return 0;
}

int Focalized_assignmentPlace(int quick, uint32_t key, struct Focalized_AssignmentPlace *out)
{
    const struct place *place = quick ? q_places : fn_places;
    const unsigned int count = quick ? sizeof q_places / sizeof *q_places : sizeof fn_places / sizeof *fn_places;
    struct xpp_menu_assignment_home home;
    if (key == (quick ? XPP_Q_CHOICE_NONE : XPP_FN_CHOICE_NONE)) {
        out->none = 1;
        return 1;
    }
    if (stock_place(place, count, key, out)) return 1;
    if (!xpp_menu_assignment_home(key, &home)) return 0;
    out->mod = 1;
    /* An action no menu lists stands with the stock function it names. */
    if (!quick && !home.list && home.after_key &&
        stock_place(place, count, home.after_key - 1u, out)) return 1;
    out->heading = home.page;
    switch (home.list) {
    case XPP_MENU_SETUP_IMAGE: out->tab = FOCALIZED_ASSIGNMENT_IMAGE; break;
    case XPP_MENU_SETUP_AFMF: out->tab = FOCALIZED_ASSIGNMENT_FOCUS; break;
    case XPP_MENU_SETUP_SHOOTING:
    case XPP_MENU_SETUP_BKT: out->tab = FOCALIZED_ASSIGNMENT_SHOOTING; break;
    case XPP_MENU_SETUP_MOVIE: out->tab = FOCALIZED_ASSIGNMENT_MOVIE; break;
    case XPP_MENU_SETUP_SCREEN:
        if (!out->heading) out->heading = "SCREEN";
        /* fall through */
    default: out->tab = FOCALIZED_ASSIGNMENT_SETUP; break;
    }
    return 1;
}
#endif
