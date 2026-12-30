#ifndef X70_MENU_SETUP_H
#define X70_MENU_SETUP_H

#include "fm_event.h"

struct x70_settings_file;

enum x70_menu_style {
    X70_MENU_STYLE_STOCK,
    X70_MENU_STYLE_X100VI,
    X70_MENU_STYLE_CUPERTINO,
    X70_MENU_STYLE_TEENAGE,
    X70_MENU_STYLE_EVA01,
    X70_MENU_STYLE_FUJIMOD,
    X70_MENU_STYLE_COUNT,
};

/* One saved value, shared by the GL entry gate and stock drawing. */
extern volatile int x70_menu_style_selected;
extern struct x70_settings_file x70_menu_settings;

/* QUICK START (lib/quick-start): sleep window in seconds after POWER OFF,
 * 0 for OFF. Stored in the menu section as "quick_start" minutes (0, 10, 23). */
#define X70_QUICK_START_10_MIN 600
#define X70_QUICK_START_23_MIN 1428   /* stock HIGH PERFORMANCE window, one hardware sleep */
extern volatile int x70_quick_start_seconds;

/* FUJIMOD uses ordinary stock drawing when yielding a native screen. */
static inline enum x70_menu_style x70_menu_stock_style(void)
{
    int style = x70_menu_style_selected;
    return style == X70_MENU_STYLE_FUJIMOD ? X70_MENU_STYLE_STOCK : style;
}

/* Optional renderer capabilities, resolved by the linked image. */
int x70_menu_style_has_focalized_ui(void);
int x70_menu_style_has_themes(void);
/* CUPERTINO, TEENAGE and EVA-01 (menu-theme with FM_MENU_THEME_EXTRAS). */
int x70_menu_style_has_extra_themes(void);
enum x70_menu_style x70_menu_style_choice(unsigned int index);
void x70_menu_style_set(enum x70_menu_style style);
/* Emitted after x70_menu_style_set changes the style, so a renderer can
 * switch the open menu. */
FM_NOTICE_EVENT(FM_MenuStyleChanged, FM_EVENT_TASK, "emitter locks", FM_EVENT_MAY_SCHEDULE, 0);

#endif
