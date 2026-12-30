/* A mod-owned row's values, read and chosen by its property, for pages other than the stock menu
 * (Focalized UI's menu page). The row is the declaration's own: its choices are the entry's
 * values, a choice runs the declaration's handler (an XPP_MENU_ENTRY's set, an item's catalog
 * apply and commit) and no stock apply path is involved. UI task only. */
#ifndef XPP_MENU_PROPERTY_H
#define XPP_MENU_PROPERTY_H

/* The number of values the entry that owns `property` offers now (a catalog's count() is asked live);
 * 0 for a property no entry owns and for a row that is not a plain list of values (a row with an
 * .activate action, a page, a dynamic page, a hidden item). */
unsigned int xpp_menu_property_values(unsigned int property);
/* The label of value `index` (ASCII, from the declaration; a catalog's label() is asked live), or 0.
 * A row with an .activate action answers too: it shows its value, though its values are not a list. */
const char *xpp_menu_property_label(unsigned int property, unsigned int index);
/* 1 when value `index` of that entry may be chosen now (its catalog's allowed(), else 1). */
int xpp_menu_property_allowed(unsigned int property, unsigned int index);
/* The value in use, or -1 when none is: a catalog whose current() is negative (RECIPES before a recipe is applied).
 * Stock's getter answers the first value for such a row, because a list of stock's must open somewhere, so a page
 * that applies only a changed value asks here. */
int xpp_menu_property_current(unsigned int property);
/* Choose value `index`: the entry's handler applies it and the catalog commits it, as MENU/OK on
 * the stock menu's popup does. 1 when applied, 0 for a refused or unknown choice. */
int xpp_menu_property_choose(unsigned int property, unsigned int index);
/* The page a row opens whose child table has `property` and only carries the row's current-value
 * caption (a page item with .value_resource_fn: stock's list draws that table and the engine swaps
 * the page in when stock opens the row); 0 for any other property. A page that reads the tables
 * itself opens this page for the row. A page several rows open (.open_page) takes the row it was
 * last asked for as its context and is evaluated in it. */
struct menu_table;
const struct menu_table *xpp_menu_property_page(unsigned int property);
/* For a property of a row that shares its page (.open_page), that page; 0 for any other property.
 * Unlike xpp_menu_property_page this leaves the page's context alone: a reader of rows asks this, and
 * calls xpp_menu_property_page when the row is followed. */
const struct menu_table *xpp_menu_property_shared_page(unsigned int property);
/* That row's current-value caption now (the page item's .value_resource_fn answer as a text word: a
 * stock resource, or the declared text word of a mod text). Also that of a value item that declares a
 * .value_resource_fn and has no current choice to name: a catalog row none of whose choices is current
 * (current() is negative), whose value is that caption and not the first choice's label, or an item
 * without a catalog. 0 for any other property. */
unsigned int xpp_menu_property_caption(unsigned int property);
/* The setting table of the stock row a rule (XPP_MENU_ROW_RULE) hides and whose setting is `property`; 0 for
 * a setting no hidden row edits. Hiding takes the row out of the engine's lists only: the setting stays, and the Q menu
 * still offers it. */
const struct menu_table *xpp_menu_hidden_setting(unsigned int property);
/* 1 when choosing value `index` of that entry keeps its list open (the catalog's keep_open: a page
 * turn rather than a value), so the page shows the list again on the rows it now reports. */
int xpp_menu_property_keeps_open(unsigned int property, unsigned int index);

/* The engine's built pages: the page tables whose rows the engine lists itself, so a front end
 * that draws the tables can open every page of a mod (under a stock tab or under another page)
 * and not only the pages stock's menu opens. A page is built when it lists at least one row; a
 * page's caption copy (xpp_menu_property_page's property) is not one. */
/* The index of `table` among the built pages, or -1 for any other table (a stock table, an
 * entry's option table, a caption copy, a page that lists no row now). */
int xpp_menu_property_page_index(const struct menu_table *table);
/* Built page `index`'s table, or 0 when that page lists no row now. */
const struct menu_table *xpp_menu_property_page_at(unsigned int index);
/* 1 when list row `key` (a key of the engine's: an entry, an item or a page) is a heading: a
 * caption that holds no value and opens nothing. 0 for every other key, and before the tables are
 * built. */
int xpp_menu_property_heading(unsigned int key);
/* 1 when list row `key` has an .activate: it opens a screen of its own through stock's key path (a
 * row that also lists values, such as TONE CURVE's, is no plain value for a front end). 0 for every
 * other key, and before the tables are built. */
int xpp_menu_property_activates(unsigned int key);
/* The stable name of the declaration behind list row `key` (an entry's or an item's identity: what
 * a saved MY MENU pin names), or 0 for a key the engine does not own and before the tables are
 * built. A page's row names the page item. */
const char *xpp_menu_row_identity(unsigned int key);
/* Rebuild every page's rows from the declarations (visible(), titles, catalogs), as opening a page
 * in stock's menu does. 0 when it did; -1 while the tables are not built, the engine refused them
 * or stock's menu is open (stock owns the tables then). The page tables keep their addresses, but
 * a row may have moved or gone: a reader of the rows rereads them. UI task only. */
int xpp_menu_pages_refresh(void);

#endif
