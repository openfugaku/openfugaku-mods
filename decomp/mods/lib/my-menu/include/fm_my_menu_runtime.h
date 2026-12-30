#ifndef FM_MY_MENU_RUNTIME_H
#define FM_MY_MENU_RUNTIME_H

#include "fm_my_menu.h"

enum FM_MyMenuViewRequest {
    FM_MY_MENU_OPEN_ADD_ITEMS,
    FM_MY_MENU_OPEN_EDITOR,
    FM_MY_MENU_OPEN_SETTINGS,
    FM_MY_MENU_OPEN_PROFILES,
};

/* Configure the body's canonical names and the interface's navigation.
 * A menu session begins at open, and providersChanged also invalidates the
 * cache if the frontend changes the tree during that session. */
struct FM_MyMenuFrontend {
    const struct FM_MyMenuIdentity *identity;
    void *context;
    FM_MenuId (*focused)(void *);
    void (*open)(void *, enum FM_MyMenuViewRequest);
    void (*pin_result)(void *, FM_MenuId, enum FM_MyMenuResult);
};
void FM_MyMenu_configure(const struct FM_MyMenuFrontend *);
void FM_MyMenu_providersChanged(void);

/* 1 writable, 0 waiting for the current SD card, negative read-only.
 * Model access and edit calls belong to the frontend task. An edit owns the
 * active profile at begin time. Switching profiles is allowed, but entry and
 * profile edits still target the original profile. Always commit or cancel. */
int FM_MyMenu_loadStatus(void);
const struct FM_MyMenu *FM_MyMenu_model(void);
struct FM_MyMenu *FM_MyMenu_beginEdit(void);
/* Show profile `index` in place of the active one, which stays the saved
 * choice; -1 goes back to it. Edits go to the profile on show, and choosing
 * a profile ends the replacement. True while one is shown. */
bool FM_MyMenu_show(int index);
/* Edit a profile by stable ID while keeping the current profile selected.
 * The selected profile is temporarily active inside this transaction. */
struct FM_MyMenu *FM_MyMenu_beginProfileEdit(const char *id);
void FM_MyMenu_cancelEdit(void);
bool FM_MyMenu_commitEdit(void);
enum FM_MyMenuResult FM_MyMenu_toggleNode(FM_MenuId);

#endif
