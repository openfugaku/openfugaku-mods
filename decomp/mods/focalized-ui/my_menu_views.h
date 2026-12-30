#ifndef FOCALIZED_MY_MENU_VIEWS_H
#define FOCALIZED_MY_MENU_VIEWS_H

#include "fm_my_menu_runtime.h"

struct Focalized_MyMenuControl {
    const char *name, *label;
    unsigned int key;
};

struct Focalized_MyMenuBody {
    const struct Focalized_MyMenuControl *controls;
    unsigned int control_count;
    bool show_pin_control_in_feedback;
    /* OPEN MENU TO: the pages the menu can open on besides its last position
     * (name stored in MYMENU.JSN, label shown; key is the body's own index). */
    const struct Focalized_MyMenuControl *open_targets;
    unsigned int open_target_count;
    unsigned int (*icon)(const char *name);
    const char *(*category)(FM_MenuId tab, unsigned int *glyph);
};

unsigned int Focalized_myMenuProfileGlyph(const char *name);
const struct Focalized_MyMenuBody *Focalized_sessionMyMenuBody(void);
void Focalized_myMenuConfigure(void);
int Focalized_myMenuPinKey(unsigned int key);
void Focalized_myMenuSelected(FM_MenuId row, int rail);
/* The focused MY MENU row, FM_MENU_NONE while the rail has focus. */
FM_MenuId Focalized_myMenuFocused(void);
/* The open target's key, or -1 for the last position (or no MY MENU model). */
int Focalized_myMenuOpenTarget(void);
int Focalized_myMenuKey(void *context, unsigned int key);
int Focalized_myMenuPinned(FM_MenuId row);
unsigned int Focalized_myMenuGlyph(unsigned int *profile_glyph);
void Focalized_myMenuCycle(void);
int Focalized_myMenuFeedback(void);
void Focalized_myMenuTitle(struct FM_Text *title);
struct Focal_Row;
void Focalized_myMenuRow(FM_MenuId id, struct Focal_Row *row);
FM_MenuViewFunction MyMenuIcon;

#endif
