#ifndef FM_MENU_DECLARE_H
#define FM_MENU_DECLARE_H

#include "fm_menu.h"

/* Declaring a menu (DESIGN.md, "Declaring actions and menus").
 *
 *     FM_MENU(light_leaks,
 *         PAGE("LIGHT LEAKS",
 *             TEXT(LightLeaks_pageText),
 *             VALUE(light_leaks_level, TEXT(LightLeaks_levelText)),
 *             GROUP(look, "LOOK", VALUE(light_leaks_color, DETAIL_VIEW(SwatchGrid))),
 *             INFO(count, "FRAMES", LightLeaks_framesText, STATUS(LightLeaks_framesStatus)),
 *             ROWS(LightLeaks_presetCount, LightLeaks_presetNode)));
 *     FM_MENU_ATTACH(light_leaks, IN(screen_setup), ORDER(10));
 *
 * The build reads these lines from the linked components' sources
 * (generate.py), checks them, numbers every node and writes the tables the
 * mod menu provider serves. The compiler sees only an empty declaration.
 *
 * A third argument, INTERFACE, declares an unattached tree an interface
 * opens by id. Its nodes receive no stock records. An interface LINK can
 * take OPTIONAL for a feature that may be absent from the build.
 * LABEL on a LINK supplies text or a function that writes an FM_Text.
 * An empty label leaves the target's label in place.
 *
 * FM_MENU_ATTACH places a tree in a stock page, after a stock row, in place
 * of a stock row, or in another declared page or group. Among menus attached
 * at the same place, ORDER(n) puts a lower order first; equal orders keep
 * build order, and a menu that names none has order 0.
 *
 * SET_UP_RESET: the camera's own SET-UP RESET puts every value of the tree
 * back to its default, also those of trees attached inside it. It is asked
 * for tree by tree because some rows of SET UP set up the mods themselves.
 * It works where the menu engine hears that reset, on a target with
 * XPP_MENU_RESET (lib/menu/xpp, "Stock's menu resets"); elsewhere the word
 * changes nothing.
 *
 *     FM_MENU_ATTACH(eye_sensor_delay, IN(screen_setup), SET_UP_RESET);
 *
 *     FM_MENU_ATTACH(clarity, AFTER(shooting.noise_reduction));
 *     FM_MENU_ATTACH(clarity_raw, OPTIONAL(AFTER(raw_conversion.sharpness)));
 *
 * A stock row name is page.row from stock-occurrences.json. Each attachment
 * has one destination. A body must bind a required stock occurrence.
 * OPTIONAL(place) omits an unavailable occurrence from that build.
 * REPLACE(row) takes that stock row's place and may be used once per row.
 *
 * The attachment's saved name defaults to its tree name. Use NAME(placement)
 * to attach the same tree again under a distinct name in its component.
 * ALIAS(previous_name) adds a direct alias for that placement and its named
 * children. Named copies have their own live nodes and records. An explicit
 * NAME different from the tree uses tree__placement as its C symbol path.
 *
 *     FM_MENU_ATTACH(library, IN(shooting), NAME(shooting_library));
 *     FM_MENU_ATTACH(library, IN(setup), NAME(setup_library));
 *
 *     FM_MENU_ATTACH(library, IN(shooting), RECORD(library_row));
 *
 * RECORD(record) names the lib/menu record the mod wrote itself for the
 * tree's root, with `.tree_node = FM_MENU_library`. The build writes no
 * record for that tree: stock's own menus show the mod's record and what
 * it opens, and the tree lists the declared root where that record is. A
 * node inside such a tree names its record the same way,
 * VALUE(library_sort, RECORD(library_sort_row)), so the row is known by
 * one name in both.
 *
 * A function named in a tree is called from those tables, so it is not
 * static:
 *
 *     void LightLeaks_framesText(struct FM_Text *out);                INFO
 *     void LightLeaks_levelText(struct FM_Text *out);                VALUE's TEXT
 *     void LightLeaks_resetText(struct FM_Text *out);                COMMAND's TEXT
 *     void LightLeaks_pageText(struct FM_Text *out);                 PAGE's TEXT
 *     enum FM_MenuStatus LightLeaks_framesStatus(void);               STATUS
 *     void LightLeaks_enter(void);                                    PAGE's ENTER
 *     void LightLeaks_leave(void);                                    PAGE's LEAVE
 *     void LightLeaks_itemIcon(struct FM_Icon *out);                 ICON
 *     int LightLeaks_presetCount(uint32_t parent);                    ROWS
 *     void LightLeaks_presetNode(uint32_t item, struct FM_MenuNode *out);
 *     uint32_t LightLeaks_presetItem(uint32_t parent, int index);     ROWS, optional
 *     uint32_t LightLeaks_presetParent(uint32_t item);                ROWS, optional
 *
 * ROWS stands for rows computed while the camera runs. `parent` and `item`
 * are handles the mod chooses, nonzero and below 0x10000; the parent is zero
 * for the rows of the page itself. Without an item function a row's handle
 * is its position plus one. A row the node function describes as a page has
 * rows of its own from the same functions; the parent function then says
 * which row a row is inside (zero for the page itself).
 *
 * In a tree whose mod writes the records itself (FM_MENU_ATTACH's RECORD),
 * a ROWS may name the record its mod wrote for each place, in place order:
 *
 *     ROWS(Library_count, Library_node, Library_item, Library_parent,
 *          RECORD(library_row_0), RECORD(library_row_1));
 *
 * The build writes no record for a computed row, so the record is the mod's;
 * it carries the list's id in `.tree_node` and the place plus one in
 * `.context`, and the build lists it where a tool that knows rows by record
 * looks for a computed row.
 *
 * TEXT names the function that writes a row's own short text: a value's
 * short form in place of its current option, a command's text on its row,
 * or a page's summary of its rows. INFO already names its text function
 * directly.
 *
 * ENTER and LEAVE name the functions a page runs when it is entered and
 * left. A page stock lists through a body page runs them around that page:
 * entered after the body page is entered, left before it is left.
 *
 * ICON names the function that writes a node's icon, so a fixed icon and one
 * that follows a setting are said the same way.
 *
 * The numbers are in the generated "fm_menu_declarations.h":
 * FM_MENU_light_leaks, and FM_MENU_light_leaks__look for a node by its path. */
#ifdef FM_DECLARATIONS_READ
/* The build reads the declarations from the preprocessed sources
 * (decomp/mods/lib/actions/fm_declarations.py). FM_READ_MENU and FM_READ_ATTACH
 * are not macros; the reader parses them, with the compiler's #line markers
 * giving file and line. The tree and its place stay as written. */
#define FM_MENU(...) FM_READ_MENU(__VA_ARGS__)
#define FM_MENU_ATTACH(name, ...) FM_READ_ATTACH(name, __VA_ARGS__)
#define FM_MENU_VIEW(Component) FM_READ_VIEW(Component)
#else
#define FM_MENU(name, ...) struct FM_MenuDeclared_##name
#define FM_MENU_ATTACH(name, ...) struct FM_MenuAttached_##name

/* Declare a function as a view a node can name with ITEM_VIEW or
 * DETAIL_VIEW:
 *
 *     static void SwatchGrid(const struct FM_MenuView *view) { ... }
 *     FM_MENU_VIEW(SwatchGrid);
 */
#define FM_MENU_VIEW(Component) FM_MenuViewFunction *const FM_view_##Component = Component

#endif

#endif
