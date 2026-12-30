#ifndef FM_STOCK_MENU_XP4_H
#define FM_STOCK_MENU_XP4_H

#include "fm_menu.h"

/* An X-Processor 4 body's stock menus (X-T3 5.11, X-T4 2.12) as a menu tree, read
 * in place from stock's tables (provider.c).
 *
 * The root lists the tabs of stock's two tab tables: the REC one's (I.Q. to
 * MY MENU), then the PLAY one's (PLAYBACK and its SET UP). The tabs of the
 * table that does not apply in the camera's current UI mode read
 * FM_MenuStatus_HIDDEN. The tab tables themselves are not nodes.
 *
 * A page or value row that is a shared place (lib/stock-menu) has the
 * anchor's id. Any other page is identified by its table's id, the same
 * number that selects it in stock's table array, so a page id lasts as long
 * as the firmware; any other row is its table's id and its place in that
 * table's rows. A page is the row that opens it the first time the table it
 * names as its parent lists it; any other row to the same page is a link. A
 * row whose child is an option table is a value, and a row without a child
 * is a command; a mod's row whose child names an entry's property is a
 * value. Either names its action by the row's own id. */

/* Publish the menu body and register the action provider for the anchor
 * and stock menu numbers. Called once, when the body starts its menus. */
void FM_StockMenu_boot(void);

/* The stock action provider (actions.c), which FM_StockMenu_boot registers
 * for the anchor and stock menu numbers. A value or command row's action
 * has the row's id.
 *
 * - A value lists the rows of its option table. An option row that opens a
 *   table of its own and has no caption (FILM SIMULATION's ACROS and
 *   MONOCHROME) stands for that table's rows, whose keys read
 *   FM_STOCK_ACTION_NESTED_KEY(its key, the row's key).
 * - The current option is what stock's setp_effective_get answers for the
 *   option table's property, and an option is allowed unless stock's
 *   menucom_request answers 2 for it.
 * - A value whose options carry no caption, description or artwork has no
 *   action: stock draws those lists itself.
 * - Apply commits an allowed option of an enabled value in the REC UI mode,
 *   as lib/focal/xpp-menu-model does, once stock's dependency tests pass.
 * - A value whose options are all numbers (three or more, none grouped) is
 *   a range, its options listed from the lowest number up whatever order
 *   stock lists them in (stock lists a scale from its highest step).
 * - A live picker (FM_StockMenu_xp4Live) and a range preview an option by
 *   applying it, as stock's live pickers do; ending the preview applies the
 *   option the value held when it began, and an apply keeps the option it
 *   applies. Any other value has no preview (stock commits a value when it
 *   is chosen): only ending a preview is accepted.
 * - An option row that opens a page of settings (ISO AUTO SETTING's) names
 *   that page in its `opens`.
 * - A value whose option table's property the probe captured as an ON/OFF
 *   pair (FM_STOCK_MENU_TOGGLE_PROPERTIES) is a toggle.
 * - EDIT/SAVE QUICK MENU (the Q slots' property) has no action: its options
 *   are each slot's function, which one property per slot holds. Nor has a
 *   list only stock's menu can run (FM_StockMenu_xp4StockRuns).
 * - The buttons of a list that share one property (LARGE INDICATORS' L1 to R4,
 *   FUNCTION (Fn) SETTING's) are read and applied with stock's open-button byte
 *   naming the row's button, as stock's own list leaves it.
 * - A mod's value row (FM_StockMenu_xp4ModValue) lists its declaration's values by index, the
 *   current one what stock's setp_effective_get answers for its property (lib/menu/xpp answers
 *   it), and apply chooses one through the declaration (xpp_menu_property_choose). A catalog
 *   that turns pages (RECIPES' PREV and NEXT) lists them as options with `keeps_open`: applying one
 *   turns the page and the list is read again, on the rows the catalog now reports.
 * - A command lists no options. A stock command is not run: stock's menu runs it. A mod's
 *   command row (lib/menu/xpp's action row: an item with .activate and no values, such as BACK
 *   UP INTERNAL FLASH) runs its .activate when applied, in REC or PLAY.
 */
const struct FM_ActionProvider *FM_StockMenu_xp4Actions(void);
/* Nonzero when `id` is a mod's command row, which apply runs in place. */
int FM_StockMenu_xp4ModCommand(FM_ActionId id);
/* Nonzero when value `id`'s options are a live picker's: stock's table of a picker that applies the
 * focused option (FILM SIMULATION, WHITE BALANCE, ADV. FILTER, ZEBRA SETTING). BACK keeps that option,
 * except where FM_StockMenu_xp4BackRestores answers nonzero for the row. */
int FM_StockMenu_xp4Live(FM_ActionId id);
int FM_StockMenu_xp4BackRestores(FM_MenuId id);
/* The settings of the red and blue steps of the white balance shift grid that the options of live
 * picker `id` open (the X-T4's WHITE BALANCE; an option that opens a page instead, COLOR TEMPERATURE,
 * is stock's to run), or null when they open none. */
const unsigned short *FM_StockMenu_xp4ShiftGrid(FM_MenuId id);
struct menu_table;
/* Nonzero when value or command `id` has a supported action (mod value, mod command,
 * or stock option table with at least one option). Avoids reading the current value
 * or label when callers only need to distinguish native rows from stock hand-offs. */
int FM_StockMenu_xp4HasAction(FM_ActionId id);
/* The badge stock's row draws for value `id`'s held option: word 1 of that option's record when it is
 * a stock icon id (DR100, (L) 3:2, a film, EF+M+E), else 0 (a value whose row reads text). */
uint32_t FM_StockMenu_xp4HeldBadge(FM_ActionId id);
/* Same as FM_StockMenu_xp4HeldBadge for an already-resolved stock table and row. */
uint32_t FM_StockMenu_xp4HeldBadgeRow(const struct menu_table *table, unsigned int raw);
/* The last apply (actions.c), for tests: the check it stopped at, and what stock's setting apply
 * answered when it got that far. */
enum {
    FM_STOCK_APPLY_NO_ACTION = 1, FM_STOCK_APPLY_ROW_OFF, FM_STOCK_APPLY_NOT_REC,
    FM_STOCK_APPLY_NOT_OFFERED, FM_STOCK_APPLY_STOCK, FM_STOCK_APPLY_DONE,
};
struct FM_StockMenuXp4ApplyRecord {
    uint32_t action, key, stage, admission, reason, completion;
};
extern volatile struct FM_StockMenuXp4ApplyRecord FM_StockMenu_xp4ApplyRecord;
#define FM_STOCK_ACTION_NESTED_KEY(group, key) (0x40000000u | ((group) & 0x3fffu) << 16 | ((key) & 0xffffu))

/* For actions.c: the table and row of a value or command row's id (null
 * for any other id), a stock table by its address, a row's state, the page
 * an option opens, and whether the camera is in the REC UI mode. */
struct menu_table;
const struct menu_table *FM_StockMenu_xp4Row(FM_MenuId id, unsigned int *raw);
const struct menu_table *FM_StockMenu_xp4Table(unsigned int address);
enum FM_MenuStatus FM_StockMenu_xp4RowStatus(const struct menu_table *table, unsigned int raw);
/* The page row `raw` of an option table opens (ISO AUTO SETTING's AUTO1 to
 * AUTO3 each open the page of that setting), or FM_MENU_NONE. */
FM_MenuId FM_StockMenu_xp4OptionPage(const struct menu_table *table, unsigned int raw);
int FM_StockMenu_xp4Recording(void);
/* Nonzero for an option table only stock's menu can run: its rows are commands or screens of stock's
 * (FORMAT, RESET), its cursor row is the setting itself (AF RANGE LIMITER), or it
 * holds the Q slots. Its row is a value without an action. */
int FM_StockMenu_xp4StockRuns(const struct menu_table *setting);
/* What the body's lists (generate.py) say of an option table, by its property: its rows with settings of
 * their own are listed as those settings (MF ASSIST); it is a check box (key 0 checked, key 1 clear); the key
 * of the one option that opens a page (AF-C CUSTOM SETTINGS' SET 6), 0xffff when every option does, or -1; and the body's name for option
 * `key`, or null. */
int FM_StockMenu_xp4GroupedList(unsigned int property);
int FM_StockMenu_xp4CheckBox(unsigned int property);
int FM_StockMenu_xp4Unchecked(unsigned int property);

/* A row the body reads and answers itself, where stock fills or runs it from code of its own (MY MENU SETTING's
 * lists): answered zeroed, and left so for any other row. A label replaces stock's words, a value is shown beside
 * it, `options` is the list the row opens instead of its child, `key` the option of it the row holds, and a command
 * is run by FM_StockMenu_xp4OwnRun on the UI task. */
struct FM_StockMenuXp4OwnRow {
    unsigned char own, hidden, disabled, command, has_key;
    unsigned int key;
    const struct menu_table *options;
    char label[sizeof ((struct FM_Text *)0)->utf8], value[12];
};
void FM_StockMenu_xp4OwnRow(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out)
    __attribute__((weak));
int FM_StockMenu_xp4OwnRun(const struct menu_table *table, unsigned int raw) __attribute__((weak));
/* A page of stock's is entered. */
void FM_StockMenu_xp4Entered(const struct menu_table *page) __attribute__((weak));
/* The table with stock's index `id`, or null. */
const struct menu_table *FM_StockMenu_xp4TableOf(unsigned int id);
/* The same, answered zeroed where the body has none. */
void FM_StockMenu_xp4ReadOwn(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out);

/* A setting the body stores itself, for one whose stock pages do more, or less, than stock's row apply: option
 * `key` of `property`, chosen on row `id`. Asked once stock allows the option, on the UI task. */
enum FM_StockMenuXp4Own { FM_STOCK_MENU_NOT_OWN, FM_STOCK_MENU_OWN_DONE, FM_STOCK_MENU_OWN_REFUSED };
enum FM_StockMenuXp4Own FM_StockMenu_xp4OwnApply(FM_MenuId id, unsigned int property, unsigned int key)
    __attribute__((weak));
int FM_StockMenu_xp4PagedKey(unsigned int property);
const char *FM_StockMenu_xp4OptionName(unsigned int property, unsigned int key);
/* A row's label: the body's caption for the list or page it opens, else stock's words. */
struct FM_Text;
void FM_StockMenu_xp4RowLabel(const struct menu_table *table, unsigned int raw, struct FM_Text *out);
/* The property of a mod's value row `raw` of `table` (lib/menu/xpp's entry row: its child table's
 * property is the entry's, whose values xpp_menu_property.h lists and chooses), else 0. */
unsigned int FM_StockMenu_xp4ModValue(const struct menu_table *table, unsigned int raw);

/* Which tab table lists root child `id` (0 the REC one, 1 the PLAY one, 2 the movie position's), a
 * tab or a link, with its row there in `index`; -1 for any other node. */
int FM_StockMenu_xp4TabPlace(FM_MenuId id, unsigned int *index);
/* The property of the table a value or command row opens (its options), or
 * 0 when the row opens none. */
unsigned int FM_StockMenu_xp4OptionProperty(FM_MenuId id);
/* Nonzero when value `id` is one of the display's adjustments, whose slider draws over the live image;
 * when row `id` is EDIT/SAVE QUICK MENU; and when page `id` is HIGHLIGHT and SHADOW alone (the X-T4's
 * TONE CURVE), which the body draws as one editor. */
int FM_StockMenu_xp4DisplayAdjustment(FM_MenuId id);
int FM_StockMenu_xp4QuickSlots(FM_MenuId id);
int FM_StockMenu_xp4ToneEditor(FM_MenuId id);
/* The property of page `id`'s table (MOVIE MODE's 0x2a4), or 0 for any other id. */
unsigned int FM_StockMenu_xp4PageProperty(FM_MenuId id);
/* The way stock's menu reaches node `id`: the tables from the tab table
 * that lists its tab down to the one that lists the node, each with the key
 * of its row on the way. Returns how many it wrote, or 0 when the way is
 * longer than `capacity` or cannot be read. */
unsigned int FM_StockMenu_xp4Route(FM_MenuId id, const struct menu_table **tables, unsigned int *keys,
                                   unsigned int capacity);
/* Nonzero when node `id` is a row of stock's without a table of its own: the OK that ends its way runs it, or asks
 * first (FORMAT's slots, PIXEL MAPPING). */
int FM_StockMenu_xp4Command(FM_MenuId id);
/* Nonzero when that OK runs it without a question (SENSOR CLEANING now): the way to it stops short of the OK. */
int FM_StockMenu_xp4RunsAtOnce(FM_MenuId id);
/* Zero for a tab page the STILL/MOVIE lever's position does not show; always nonzero on a body whose
 * tabs do not change with the lever, and in playback. */
int FM_StockMenu_xp4TabInUse(FM_MenuId page);
/* Section `index` of the grouped SHOOTING MENU (fm_stock_menu_facts.h): its title (null: the tab
 * page's own), the tab page
 * whose rows it lists, and the ids of those rows in order, the first `capacity` of them written to
 * `rows`. A section lists the rows its keys name, each with FujiMod's rows right behind it, then,
 * when it takes the remaining rows, every other row of its tab that no section names, in stock's order.
 * Returns how many rows it lists, which may be more than `capacity`, or -1 past the last section.
 * A section whose tab cannot be read lists no rows, under no page (FM_MENU_NONE). */
int FM_StockMenu_xp4Section(unsigned int index, const char **title, FM_MenuId *page, FM_MenuId *rows,
                            unsigned int capacity);
/* The table and row node `id` names (raw -1 for a page), or null; and the node of table `id` the
 * provider lists: the page itself (`row` 0; FM_MENU_NONE for a tab table or a table that is no
 * page), or the node its row with `key` shows (`row` 1). For identity.c. */
const struct menu_table *FM_StockMenu_xp4Node(FM_MenuId id, int *raw);
FM_MenuId FM_StockMenu_xp4NodeOf(unsigned int id, unsigned int key, int row);
/* The key of the row of lib/menu/xpp's that node `id` is (a page: the row that opens it), or 0 for
 * a stock node and for a node of no row of the engine's. */
unsigned int FM_StockMenu_xp4ModKey(FM_MenuId id);
/* The node of the first row of the engine's, in the order the tabs list them, whose declaration has
 * `identity` (xpp_menu_row_identity): the page when the row opens one that sits there. FM_MENU_NONE
 * when no row has it. */
FM_MenuId FM_StockMenu_xp4ModNode(const char *identity);
/* What a text is, for the body that reads it: a tab's title, whose leading pictogram the body may
 * draw elsewhere (its rail), or any other label, value or option caption, which stock draws with
 * its pictograms. */
enum FM_StockMenuXp4TextRole { FM_STOCK_MENU_TEXT_CAPTION, FM_STOCK_MENU_TEXT_TITLE };
/* Defined by a body that reads stock's resource text: the text of
 * `resource` in `out`, nonzero when it has one. Without it a label or
 * caption carries its resource id alone. */
extern int FM_StockMenu_xp4ResourceText(uint32_t resource, enum FM_StockMenuXp4TextRole role, char *out,
                                        unsigned int capacity) __attribute__((weak));
/* Defined by a body that names some options itself: in `out`, the caption of option `key` of the
 * option table of `property` (SELECT CUSTOM SETTING's slots by the names EDIT CUSTOM NAME gave them),
 * nonzero when it has one. Otherwise, and for an option without a caption of its own, the option
 * reads its record's caption. */
extern int FM_StockMenu_xp4OptionText(unsigned int property, unsigned int key, char *out, unsigned int capacity)
    __attribute__((weak));
/* Defined by a body that names the rows of a page of stock's commands whose tables hold no words (DELETE PAIRING
 * REG.'s devices): in `out`, the caption of row `key` of the page of `property`, nonzero when it has one. */
extern int FM_StockMenu_xp4CommandText(unsigned int property, unsigned int key, char *out, unsigned int capacity)
    __attribute__((weak));
/* Defined by a body whose screens are laid out in passes: a number that is the same for the length of
 * one pass and another in the next, 0 outside a pass. Stock's dependency check of an option reads
 * many settings, and one pass asks it many times for the same options: within a pass, and until the
 * menu tree's revision advances, an option's answer is asked once. Without this, or outside a pass,
 * every answer is stock's own at that moment. */
extern uint32_t FM_StockMenu_xp4ReadingPass(void) __attribute__((weak));
/* Stock's row state (menucom_request) of the row `key` of `property`, asked once within a reading pass. */
extern int FM_StockMenu_xp4RowAnswer(unsigned int property, unsigned int key);
/* While on, within a reading pass, a question asked in an earlier pass answers as it did then and is owed: for a page
 * that opens and lists more rows than it shows. Off again before a row is drawn. FM_StockMenu_xp4AnswersOwed: nonzero
 * while answers are owed (an interrupt may ask). FM_StockMenu_xp4AnswersCheck asks stock for them, on the UI task and
 * outside a pass, announces a change of the menu tree when one is different, and then returns 1. An apply ends it until
 * FM_StockMenu_xp4AnswersOpening (the menu opens). */
void FM_StockMenu_xp4AnswersOpening(void);
void FM_StockMenu_xp4AnswersKept(int on);
int FM_StockMenu_xp4AnswersOwed(void);
int FM_StockMenu_xp4AnswersCheck(void);
/* Defined by a body that keeps more of stock's answers for the length of a pass: drop them, a setting is applied. */
extern void FM_StockMenu_xp4AnswersForgotten(void) __attribute__((weak));
/* Defined by a body with work of its own after a setting is applied (SELECT SLOT's new slot goes to the
 * media task, which stock's menu tells as it closes): the property an apply has just stored. */
extern void FM_StockMenu_xp4Applied(unsigned int property) __attribute__((weak));
/* Nonzero when `id` is a page (no tab) none of whose rows has a caption with text: each caption word
 * is 0 or a stock icon id (MOVIE MODE, DATE/TIME, INTERVAL TIMER SHOOTING, TIME DIFFERENCE). Stock
 * draws those screens itself. */
int FM_StockMenu_xp4Uncaptioned(FM_MenuId id);
/* A setting row's caption: word 1 of its record, or word 2 where a page below a tab keeps it. */
uint32_t FM_StockMenu_xp4RowCaption(const struct menu_table *table, unsigned int raw);
/* `out` names `resource` and, when the body reads stock text, holds it: a caption, or a tab's
 * title. */
void FM_StockMenu_xp4Text(struct FM_Text *out, uint32_t resource);
void FM_StockMenu_xp4Title(struct FM_Text *out, uint32_t resource);
/* Defined by a body that presents some nodes its own way: called for each
 * node the provider describes, before the menu tree applies the action's
 * status, to set its views (a screen stock draws itself) or kind. */
extern void FM_StockMenu_xp4Views(FM_MenuId id, struct FM_MenuNode *node) __attribute__((weak));

#endif
