#ifndef FM_XPP_MENU_ROWS_H
#define FM_XPP_MENU_ROWS_H

#include "fm_menu.h"

struct Focal_Row;
struct menu_table;

enum FM_XppMenuVisibility {
    FM_XppMenu_DISABLED = 2,
    FM_XppMenu_HIDDEN = 3,
};

unsigned int FM_XppMenu_visibleRows(const struct menu_table *table, unsigned int count,
                                  unsigned int empty_key, unsigned char *states,
                                  unsigned short *visible_rows);

enum {
    FM_XPP_STOCK_ROOT = FM_ID_STOCK_MENU_FIRST,
    FM_XPP_STOCK_ROW_FIRST = FM_ID_STOCK_MENU_FIRST + 1,
    FM_XPP_MOD_ROW_FIRST = FM_ID_STOCK_MENU_FIRST + 0x100,
    FM_XPP_SECTION_ROW_FIRST = FM_XPP_MOD_ROW_FIRST + (8 << 8),
};

unsigned int FM_XppMenu_tabCount(void);
unsigned int FM_XppMenu_tabKey(unsigned int tab);
int FM_XppMenu_tabOfKey(unsigned int key);
int FM_XppMenu_tabTitle(unsigned int tab, char *out, unsigned int capacity);
unsigned int FM_XppMenu_rowCount(unsigned int tab);
unsigned int FM_XppMenu_rowKey(unsigned int tab, unsigned int row);
int FM_XppMenu_rowEnabled(unsigned int tab, unsigned int row);
int FM_XppMenu_rowRead(unsigned int tab, unsigned int row, struct Focal_Row *out);
int FM_XppMenu_rowOf(FM_MenuId id, unsigned int *tab, unsigned int *row);
FM_MenuId FM_XppMenu_rowId(unsigned int tab, unsigned int row);
int FM_XppMenu_hasChoices(unsigned int tab, unsigned int row);
int FM_XppMenu_openChoices(unsigned int tab, unsigned int row, unsigned int *current);
unsigned int FM_XppMenu_choiceCount(void);
unsigned int FM_XppMenu_choiceKey(unsigned int option);
int FM_XppMenu_choiceRow(unsigned int option, struct Focal_Row *out);
int FM_XppMenu_choiceApply(unsigned int option);
/* The open list is the body's live picker: close it with its row. */
void FM_XppMenu_leaveChoices(void);
/* The open list's own preview transaction: show the option with key `key`,
 * or FM_ACTION_NONE to put the value it opened with back. 0 when the body
 * has no such list open. */
int FM_XppMenu_choicePreview(unsigned int key);
/* The open list is a scale: its steps are a range (the shared slider). */
int FM_XppMenu_choiceIsRange(void);
int FM_XppMenu_busy(void);
void FM_XppMenu_activate(unsigned int tab, unsigned int row);
void FM_XppMenu_changed(void);

/* The section's opening row identifies the path, including aliases. */
FM_MenuId FM_XppMenu_sectionRow(FM_MenuId page, unsigned int raw);
int FM_XppMenu_sectionRowOf(FM_MenuId id, FM_MenuId *page,
                            const struct menu_table **table, unsigned int *raw);
int FM_XppMenu_sectionLocation(FM_MenuId id, const struct menu_table **table,
                              unsigned int *raw);
unsigned int FM_XppMenu_sectionSize(FM_MenuId page);
const struct menu_table *FM_XppMenu_rowSection(const struct menu_table *table,
                                             unsigned int raw);
int FM_XppMenu_readSectionRow(const struct menu_table *table, unsigned int raw,
                             struct Focal_Row *out);
int FM_XppMenu_readSectionRowWithState(const struct menu_table *table, unsigned int raw,
                                      unsigned int state, struct Focal_Row *out);
unsigned int FM_XppMenu_sectionRowState(const struct menu_table *table, unsigned int raw);
int FM_XppMenu_sectionChoices(const struct menu_table *table, unsigned int raw,
                             unsigned int *current);
void FM_XppMenu_activateSection(const struct menu_table *table, unsigned int raw);

/* A stock-driven page supplies its current visible rows and owns input. */
FM_MenuId FM_XppMenu_mirrorPage(const char *title, unsigned int count,
                               int (*read)(unsigned int, struct Focal_Row *),
                               void (*activate)(unsigned int));
FM_MenuId FM_XppMenu_mirrorRow(unsigned int index);
int FM_XppMenu_readMirrorRow(FM_MenuId id, struct Focal_Row *out);
int FM_XppMenu_activateMirrorRow(FM_MenuId id);

FM_MenuId FM_XppMenu_pageId(unsigned int tab);
int FM_XppMenu_pageIndex(FM_MenuId id);
void FM_XppMenu_register(void);
void FM_XppAction_register(void);
void FM_XppAction_enter(FM_MenuId id);
void FM_XppAction_leave(FM_MenuId id);

#endif
