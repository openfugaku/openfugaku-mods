#include "fm_menu_body.h"
#include "fm_menu_revision.h"
#include "fm_xpp_menu_rows.h"
#include "xpp_menu_lists.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_lists.h"
#include "focal_list_page.h"
#include <string.h>

#if defined(FM_SETTINGS_NAMED_DOCUMENTS) && defined(XPP_MY_MENU_KEY)
#include "fm_menu_declarations.h"
#endif

/* Keep row identities stable when one stock table has multiple openers.
 * Slots are assigned by opening-row identity and never recycled while the
 * provider is installed. Table pointers are resolved from the current row. */
static FM_MenuId section_pages[FM_ID_STOCK_MENU_LAST - FM_XPP_SECTION_ROW_FIRST];
static unsigned int section_count;

int FM_XppMenu_sectionLocation(FM_MenuId id, const struct menu_table **table,
                              unsigned int *raw)
{
    unsigned int tab, visible;
    if (FM_XppMenu_sectionRowOf(id, 0, table, raw)) return 1;
    if (!FM_XppMenu_rowOf(id, &tab, &visible)) return 0;
    *table = FM_XppStock_tabTable(tab);
    *raw = FM_XppStock_tabRawIndex(tab, visible);
    return *table && *raw != ~0u;
}

/* A page's table and its number of rows. */
struct section {
    FM_MenuId page;
    FM_MenuRevision revision;
    const struct menu_table *table;
    const struct menu_row *rows;
    unsigned int count;
};

/* Finding a page's table climbs to the tab and searches stock's tables, and one
 * read of a row asks for it about ten times: without this it is most of a long
 * list's layout. The pages asked for last, newest first, keep their table until
 * the menu's revision moves on. A row that opens no page is not kept: every row
 * is asked whether it does, and would push its own page out. */
static struct section sections[4];

/* The count still ends the rows where they are now. */
static int section_current(const struct section *section, FM_MenuRevision revision)
{
    return section->table && section->revision == revision &&
        section->table->rows == section->rows &&
        (unsigned int)section->rows[section->count].key == XPP_MENU_ROW_END &&
        (unsigned int)section->rows[section->count - 1u].key != XPP_MENU_ROW_END;
}

static const struct menu_table *section_table(FM_MenuId page, unsigned int *count)
{
    enum { KEPT = sizeof sections / sizeof sections[0] };
    const FM_MenuRevision revision = FM_Menu_revision();
    struct section found;
    unsigned int at, raw;
    for (at = 0; at < KEPT; ++at)
        if (sections[at].page == page && section_current(&sections[at], revision)) break;
    if (!at) {
        *count = sections[0].count;
        return sections[0].table;
    }
    if (at < KEPT) {
        found = sections[at];
    } else {
        const struct menu_table *opener;
        found = (struct section){.page = page, .revision = revision};
        if (FM_XppMenu_sectionLocation(page, &opener, &raw))
            found.table = FM_XppMenu_rowSection(opener, raw);
        found.count = FM_XppStock_tableRows(found.table);
        *count = found.count;
        if (!found.count) return found.table;
        found.rows = found.table->rows;
        at = KEPT - 1u;
    }
    memmove(sections + 1, sections, at * sizeof *sections);
    sections[0] = found;
    *count = found.count;
    return found.table;
}

unsigned int FM_XppMenu_sectionSize(FM_MenuId page)
{
    unsigned int count;
    (void)section_table(page, &count);
    return count;
}

FM_MenuId FM_XppMenu_sectionRow(FM_MenuId page, unsigned int raw)
{
    unsigned int slot = 0;
    while (slot < section_count && section_pages[slot] != page) ++slot;
    if (slot == sizeof section_pages / sizeof section_pages[0]) return FM_MENU_NONE;
    if (slot == section_count) section_pages[section_count++] = page;
    return FM_Id_make(FM_XPP_SECTION_ROW_FIRST + slot, raw);
}

int FM_XppMenu_sectionRowOf(FM_MenuId id, FM_MenuId *page,
                            const struct menu_table **table, unsigned int *raw)
{
    const unsigned int number = FM_Id_number(id);
    if (number < FM_XPP_SECTION_ROW_FIRST) return 0;
    const unsigned int slot = number - FM_XPP_SECTION_ROW_FIRST;
    if (slot >= section_count) return 0;
    unsigned int count;
    *table = section_table(section_pages[slot], &count);
    *raw = FM_Id_item(id);
    if (*raw >= count) return 0;
    if (page) *page = section_pages[slot];
    return 1;
}

static struct {
    struct FM_Text title;
    unsigned int count;
    int (*read)(unsigned int, struct Focal_Row *);
    void (*activate)(unsigned int);
} mirror;

static FM_MenuId mirror_id(void)
{
    return FM_Id_make(FM_ID_STOCK_MENU_LAST, 0xffffu);
}

FM_MenuId FM_XppMenu_mirrorPage(const char *title, unsigned int count,
                               int (*read)(unsigned int, struct Focal_Row *),
                               void (*activate)(unsigned int))
{
    size_t length = strlen(title);
    if (length >= sizeof mirror.title.utf8) length = sizeof mirror.title.utf8 - 1u;
    memcpy(mirror.title.utf8, title, length);
    mirror.title.utf8[length] = 0;
    mirror.count = count;
    mirror.read = read;
    mirror.activate = activate;
    return mirror_id();
}

FM_MenuId FM_XppMenu_mirrorRow(unsigned int index)
{
    return index < mirror.count ? FM_Id_make(FM_ID_STOCK_MENU_LAST, index) : FM_MENU_NONE;
}

int FM_XppMenu_readMirrorRow(FM_MenuId id, struct Focal_Row *out)
{
    return FM_Id_number(id) == FM_ID_STOCK_MENU_LAST &&
        FM_Id_item(id) < mirror.count && mirror.read && mirror.read(FM_Id_item(id), out);
}

int FM_XppMenu_activateMirrorRow(FM_MenuId id)
{
    struct Focal_Row row;
    if (!FM_XppMenu_readMirrorRow(id, &row) || row.disabled || !mirror.activate) return 0;
    mirror.activate(FM_Id_item(id));
    return 1;
}

/* The body decides which rows name a view of their own (a value editor, a
 * stock screen stock draws itself): it sets the node's item_view or
 * detail_view. A body without any leaves every row the standard way. */
extern void FM_XppMenu_views(FM_MenuId id, struct FM_MenuNode *node)
    __attribute__((weak));

/* A declared row the body lists after a page's own rows: `index` counts them,
 * and the body's view of the page counts them in child_count. */
extern FM_MenuId FM_XppMenu_addedRow(FM_MenuId page, unsigned int index)
    __attribute__((weak));

FM_MenuId FM_MenuBody_getRootId(void)
{
    return FM_Id_make(FM_ID_STOCK_MENU_FIRST, 0xffffu);
}

FM_MenuId FM_XppMenu_pageId(unsigned int tab)
{
    if (tab >= FM_XppMenu_tabCount()) return FM_MENU_NONE;
    const unsigned int key = FM_XppMenu_tabKey(tab);
#if defined(FM_MENU_my_menu) && defined(XPP_MY_MENU_KEY)
    if (key == XPP_MY_MENU_KEY) return FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU);
#endif
#ifdef XPP_FOCAL_SETUP_TAB_KEY
    if (key == XPP_FOCAL_SETUP_TAB_KEY) return FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
#endif
    return FM_Id_make(FM_XPP_STOCK_ROOT, key);
}

int FM_XppMenu_pageIndex(FM_MenuId id)
{
#if defined(FM_MENU_my_menu) && defined(XPP_MY_MENU_KEY)
    if (id == FM_Id_make(FM_MENU_my_menu, 0)) id = FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU);
#endif
    for (unsigned int tab = 0, count = FM_XppMenu_tabCount(); tab < count; ++tab)
        if (FM_XppMenu_pageId(tab) == id) return (int)tab;
    return -1;
}

FM_MenuId FM_MenuBody_getParentId(FM_MenuId id)
{
    const struct menu_table *table;
    FM_MenuId section;
    unsigned int raw, page, visible;
#if defined(FM_MENU_my_menu) && defined(XPP_MY_MENU_KEY)
    if (id == FM_Id_make(FM_MENU_my_menu, 0)) return FM_MenuBody_getRootId();
#endif
    if (FM_Id_number(id) == FM_ID_STOCK_MENU_LAST && id != mirror_id())
        return mirror_id();
    if (FM_XppMenu_sectionRowOf(id, &section, &table, &raw)) return section;
    if (FM_XppMenu_rowOf(id, &page, &visible)) return FM_XppMenu_pageId(page);
    return FM_XppMenu_pageIndex(id) >= 0 ? FM_MenuBody_getRootId() : FM_MENU_NONE;
}

FM_MenuId FM_MenuBody_getChildId(FM_MenuId id, int index)
{
    if (index < 0) return FM_MENU_NONE;
    if (id == mirror_id()) return FM_XppMenu_mirrorRow((unsigned int)index);
    if (id == FM_MenuBody_getRootId()) {
#if defined(FM_MENU_my_menu) && defined(XPP_MY_MENU_KEY)
        if (FM_XppMenu_tabKey((unsigned int)index) == XPP_MY_MENU_KEY)
            return FM_Id_make(FM_MENU_my_menu, 0);
#endif
        return (unsigned int)index < FM_XppMenu_tabCount() ?
            FM_XppMenu_pageId((unsigned int)index) : FM_MENU_NONE;
    }
    const int page = FM_XppMenu_pageIndex(id);
    if (page < 0) {
        const unsigned int size = FM_XppMenu_sectionSize(id);
        if ((unsigned int)index < size) return FM_XppMenu_sectionRow(id, (unsigned int)index);
        return size && FM_XppMenu_addedRow ?
            FM_XppMenu_addedRow(id, (unsigned int)index - size) : FM_MENU_NONE;
    }
    return (unsigned int)index < FM_XppMenu_rowCount((unsigned int)page) ?
        FM_XppMenu_rowId((unsigned int)page, (unsigned int)index) : FM_MENU_NONE;
}

enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    unsigned int page, visible;
    *out = (struct FM_MenuNode){.id = id, .kind = FM_MenuKind_PAGE};
    if (id == mirror_id()) {
        out->label = mirror.title;
        out->child_count = (int)mirror.count;
        return FM_Result_DONE;
    }
    if (id == FM_MenuBody_getRootId()) {
        out->child_count = (int)FM_XppMenu_tabCount();
        return FM_Result_DONE;
    }
#if defined(FM_MENU_my_menu) && defined(XPP_MY_MENU_KEY)
    if (id == FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU)) {
        strcpy(out->label.utf8, "MY MENU");
        return FM_Result_DONE;
    }
#endif
    const int index = FM_XppMenu_pageIndex(id);
    if (index >= 0) {
        out->child_count = (int)FM_XppMenu_rowCount((unsigned int)index);
        /* The tab's title starts with its rail pictogram; the title bar
         * shows the name after it. */
        char title[FOCAL_TEXT_BYTES];
        const char *text = title;
        if (!FM_XppMenu_tabTitle((unsigned int)index, title, sizeof title)) return FM_Result_REJECTED;
        if ((unsigned char)text[0] == 0xef && text[1] && text[2]) text += 3;
        while (*text == ' ') ++text;
        const unsigned int length = strlen(text) < sizeof out->label.utf8 ?
            (unsigned int)strlen(text) : (unsigned int)sizeof out->label.utf8 - 1u;
        memcpy(out->label.utf8, text, length);
        out->label.utf8[length] = 0;
        return FM_Result_DONE;
    }
    const struct menu_table *table;
    unsigned int raw;
    struct Focal_Row row;
    int choices;
    if (FM_Id_number(id) == FM_ID_STOCK_MENU_LAST) {
        if (!FM_XppMenu_readMirrorRow(id, &row)) {
            out->status = FM_MenuStatus_HIDDEN;
            return FM_Result_DONE;
        }
        choices = 0;
    } else if (FM_XppMenu_sectionRowOf(id, 0, &table, &raw)) {
        const unsigned int state = FM_XppMenu_sectionRowState(table, raw);
        if (state == FM_XppMenu_HIDDEN ||
            !FM_XppMenu_readSectionRowWithState(table, raw, state, &row)) {
            out->status = FM_MenuStatus_HIDDEN;
            return FM_Result_DONE;
        }
        row.disabled = state == FM_XppMenu_DISABLED;
        choices = FM_XppMenu_sectionChoices(table, raw, 0);
    } else {
        if (!FM_XppMenu_rowOf(id, &page, &visible) ||
            !FM_XppMenu_rowRead(page, visible, &row)) return FM_Result_REJECTED;
        choices = FM_XppMenu_hasChoices(page, visible);
    }
    out->child_count = (int)FM_XppMenu_sectionSize(id);
    out->kind = out->child_count ? FM_MenuKind_PAGE :
        choices ? FM_MenuKind_VALUE : FM_MenuKind_COMMAND;
    out->action = id;
    out->status = row.disabled ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
    if (FM_Id_number(id) >= FM_XPP_SECTION_ROW_FIRST) {
        if (row.icon_glyph) out->icon = (struct FM_Icon){FM_IconKind_GLYPH, row.icon_glyph};
        else if (row.icon_vector) out->icon = (struct FM_Icon){FM_IconKind_ARTWORK, row.icon_vector};
        out->row_kind = row.kind;
        out->heading = row.action_kind == FOCAL_ITEM_HEADING;
    }
    memcpy(out->label.utf8, row.label.utf8, sizeof out->label.utf8);
    memcpy(out->value.utf8, row.value.utf8, sizeof out->value.utf8);
    if (row.value_glyph) {
        out->value_icon.kind = FM_IconKind_GLYPH;
        out->value_icon.value = row.value_glyph;
    } else if (row.value_vector) {
        out->value_icon.kind = FM_IconKind_ARTWORK;
        out->value_icon.value = row.value_vector;
    }
    out->opens = row.opens;
    out->custom = row.custom;
    out->value_max_width = row.value_max_width;
    /* The body names the view a row of its own opens (a value editor, a
     * stock screen); a tree without one draws the row the standard way. */
    if (FM_XppMenu_views) FM_XppMenu_views(id, out);
    return FM_Result_DONE;
}

void FM_MenuBody_enter(FM_MenuId id) { FM_XppAction_enter(id); }

void FM_MenuBody_leave(FM_MenuId id)
{
    FM_XppAction_leave(id == FM_MenuBody_getRootId() ? FM_MENU_NONE : id);
}

void FM_XppMenu_register(void)
{
    if (FM_Menu_getRootId() != FM_MenuBody_getRootId()) FM_MenuBody_publish();
    FM_XppAction_register();
}
