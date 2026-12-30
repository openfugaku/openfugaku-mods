/* The pages a presenter reports, as its transitions reach a subscriber. */
#include "fm_menu_shown.h"

#include <assert.h>

enum { ROOT = 0x3000, SOUND = 0x3001, OTHER = 0x3002 };

static struct FM_MenuShown last;
static unsigned int shown;

static void on_shown(const struct FM_MenuShown *transition)
{
    last = *transition;
    ++shown;
}
FM_ON(FM_MenuShown, on_shown);

static void expect(unsigned int count, unsigned int session, FM_MenuId from, FM_MenuId to)
{
    assert(shown == count && last.session == session && last.from == from && last.to == to);
    assert(last.presenter == FM_MenuPresenter_FOCAL && last.revision == FM_Menu_revision());
}

int main(void)
{
    /* A closed presenter that reports nothing has nothing to say. */
    FM_Menu_shown(FM_MenuPresenter_FOCAL, FM_MENU_NONE);
    assert(!shown);
    FM_Menu_shown(FM_MenuPresenter_FOCAL, ROOT);
    expect(1, 1, FM_MENU_NONE, ROOT);
    /* The next frame shows the same page, even after a value changed. */
    FM_Menu_advanceRevision();
    FM_Menu_shown(FM_MenuPresenter_FOCAL, ROOT);
    assert(shown == 1);
    FM_Menu_shown(FM_MenuPresenter_FOCAL, SOUND);
    expect(2, 1, ROOT, SOUND);
    FM_Menu_shown(FM_MenuPresenter_FOCAL, ROOT);
    expect(3, 1, SOUND, ROOT);
    FM_Menu_shown(FM_MenuPresenter_FOCAL, FM_MENU_NONE);
    expect(4, 1, ROOT, FM_MENU_NONE);
    FM_Menu_shown(FM_MenuPresenter_FOCAL, OTHER);
    expect(5, 2, FM_MENU_NONE, OTHER);
    /* Each presenter has pages and sessions of its own. */
    FM_Menu_shown(FM_MenuPresenter_STOCK, ROOT);
    assert(shown == 6 && last.presenter == FM_MenuPresenter_STOCK && last.session == 1 &&
           last.from == FM_MENU_NONE);
    FM_Menu_shown(FM_MenuPresenter_COUNT, ROOT);
    assert(shown == 6);
    return 0;
}
