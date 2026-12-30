#include "fm_menu_shown.h"

FM_EVENT_DEFINE(FM_MenuShown)

static struct {
    unsigned int session;
    FM_MenuId page;
    unsigned char open;
} presenters[FM_MenuPresenter_COUNT];

void FM_Menu_shown(enum FM_MenuPresenter presenter, FM_MenuId page)
{
    if ((unsigned int)presenter >= FM_MenuPresenter_COUNT)
        return;
    const FM_MenuId from = presenters[presenter].open ? presenters[presenter].page : FM_MENU_NONE;
    if (from == page)
        return;
    if (from == FM_MENU_NONE)
        ++presenters[presenter].session;
    presenters[presenter].open = page != FM_MENU_NONE;
    presenters[presenter].page = page;
    FM_MenuShown_emit(&(struct FM_MenuShown){.presenter = presenter,
        .session = presenters[presenter].session, .from = from, .to = page,
        .revision = FM_Menu_revision()});
}
