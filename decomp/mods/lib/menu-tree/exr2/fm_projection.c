/* Stock's own menus as an interface over the menu tree; see fm_projection.h. */
#include "fm_projection.h"

#include "fm_action.h"
#include "../include/fm_menu_back.h"
#include "../include/fm_mod_menu.h"
#include "../include/fm_menu_model_cost.h"

#include <stdint.h>
#include <string.h>

#define FM_PROJECTION_ROW_LIMIT 1000u
/* Stock's popup places a choice's name this far right of an icon column. */
#define FM_PROJECTION_CHOICE_INDENT 49
/* The popup text column after that indent, to the panel's right edge
 * (LCD 344..720 at the 9/8 stretch). A longer caption shrinks into it. */
#define FM_PROJECTION_CHOICE_FIT 320
/* Choices whose artwork stock can show at once: more than one popup lists.
 * Stock holds a resource's address while it draws the choice, so each
 * choice shown has a resource of its own, and the one asked for longest ago
 * is given to the next choice. */
#define FM_PROJECTION_ARTWORK_LIMIT 16u

FM_MenuId (*FM_Projection_stockPage)(const struct x70_menu_node *node);

/* What lib/menu shows is read when it asks; the text it is handed lasts
 * until it asks again. */
static struct FM_Text FM_Projection_text;

/* The row that opened the shared page `page`, or null while it is closed. */
static const struct x70_menu_item *FM_Projection_opener(const struct x70_menu_item *page)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    return page && opener && opener->open_page == page ? opener : 0;
}

/* The tree row a record stands for: a record the build wrote for a row of
 * computed content names its list in tree_node and its place, plus one, in
 * context, and the row is the list's child there. On the list's shared page
 * the list is the row that opened it. Any other record stands for the node
 * its tree_node names. Past the list's end there is no row. */
FM_MenuId FM_Projection_rowNode(const struct x70_menu_item *item)
{
    FM_MenuId list = item ? (FM_MenuId)item->tree_node : FM_MENU_NONE, row;
    int place;
    if (!item || !item->tree_node) return FM_MENU_NONE;
    if (!item->context) return list;
    place = (int)(item->context & 0xffffu) - 1;
    if (item->context & FM_PROJECTION_SHARED_PAGE) {
        const struct x70_menu_item *opener = FM_Projection_opener(item->parent_item);
        list = opener ? FM_Projection_rowNode(opener) : FM_MENU_NONE;
        if (list == FM_MENU_NONE) return FM_MENU_NONE;
    }
    /* A page's own rows are the ROWS record's, and their ids carry handles
     * the provider reads the list by, so the list is read from the record
     * rather than by naming a child of a number that has none. */
    row = FM_ModMenu_computedRow(list, place);
    if (row != FM_MENU_NONE) return row;
    /* A mod's list that ends before this place has no row here. */
    if (FM_Id_number(list) >= FM_ID_MOD_FIRST && FM_Id_number(list) <= FM_ID_MOD_LAST)
        return FM_MENU_NONE;
    return FM_Menu_getChildId(list, place);
}

static unsigned int FM_Projection_answers;

int FM_Projection_answering(void)
{
    return FM_Projection_answers != 0;
}

/* What the record's node is, from the mod that declares it. Stock asks a
 * record while it reads its own tables, so the answer does not go through
 * the whole tree, whose other half reads those tables. */
static int FM_Projection_node(const struct x70_menu_item *item, struct FM_MenuNode *out)
{
    const FM_MenuId id = FM_Projection_rowNode(item);
    int found;
    if (id == FM_MENU_NONE) return 0;
    ++FM_Projection_answers;
    found = FM_ModMenu_ownNode(id, out) == FM_Result_DONE ||
        FM_Menu_getNode(id, out) == FM_Result_DONE;
    --FM_Projection_answers;
    return found;
}

static int FM_Projection_action(const struct x70_menu_item *item, FM_ActionId *id,
                                struct FM_Action *out)
{
    struct FM_MenuNode node;
    if (!FM_Projection_node(item, &node) || node.action == FM_ACTION_NONE ||
        FM_Action_get(node.action, out) != FM_Result_DONE) return 0;
    *id = node.action;
    return 1;
}

/* lib/menu refuses a record that lists more choices than it reserved room
 * for: a computed row's options past LIMIT's are left out. */
static unsigned int FM_Projection_count(const struct x70_menu_item *item)
{
    struct FM_Action action;
    FM_ActionId id;
    if (!FM_Projection_action(item, &id, &action) || action.count <= 0) return 0;
    return item->context && (unsigned int)action.count > item->choice_capacity ?
        item->choice_capacity : (unsigned int)action.count;
}

/* The row whose choices lib/menu asks `item` for: the popup open now, when it
 * draws from this record's storage. */
static const struct x70_menu_item *FM_Projection_shown(const struct x70_menu_item *item)
{
    const struct x70_menu_item *open = item && item->context ? x70_menu_internal_active_item() : 0;
    return open && open->choice_values == item ? open : item;
}

static const char *FM_Projection_label(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_ActionId id;
    FM_Projection_text.utf8[0] = 0;
    item = FM_Projection_shown(item);
    if (FM_Projection_action(item, &id, &action) &&
        FM_Action_getOption(id, (int)index, &option) == FM_Result_DONE)
        FM_Projection_text = option.caption;
    return FM_Projection_text.utf8;
}

/* A value's option name: what saved settings keep the option by, when they
 * know the row's option. An option that names none is known by its caption,
 * which stock's Q and Fn assignment save. The text lasts until the action is
 * read again, as every text here does. */
const char *FM_Projection_choiceName(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_ActionId id;
    if (!FM_Projection_action(item, &id, &action) ||
        FM_Action_getOption(id, (int)index, &option) != FM_Result_DONE) return 0;
    if (option.name) return option.name;
    FM_Projection_text = option.caption;
    return FM_Projection_text.utf8;
}

/* The place of the option the action holds, or -1. */
static int FM_Projection_current(const struct x70_menu_item *item)
{
    struct FM_Action action;
    FM_ActionId id;
    return FM_Projection_action(item, &id, &action) ? FM_Action_optionIndex(id, action.current) : -1;
}

static void FM_Projection_apply(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_ActionId id;
    if (FM_Projection_action(item, &id, &action) &&
        FM_Action_getOption(id, (int)index, &option) == FM_Result_DONE)
        (void)FM_Action_apply(id, option.key);
}

static int FM_Projection_allowed(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_ActionId id;
    item = FM_Projection_shown(item);
    return FM_Projection_action(item, &id, &action) && action.enabled &&
        FM_Action_getOption(id, (int)index, &option) == FM_Result_DONE && option.allowed;
}

/* A value on a shared page can change which rows the page lists. */
static void FM_Projection_commit(const struct x70_menu_item *item, unsigned int index)
{
    (void)index;
    if (item->context & FM_PROJECTION_SHARED_PAGE) x70_menu_refresh();
}

/* Stock's popup tells the row which choice its cursor moved to, without
 * committing it. The action is asked to show that choice; the commit still
 * applies it through FM_Projection_choices. lib/menu passes -1 for the
 * hidden blank it opens with. */
void FM_Projection_staged(const struct x70_menu_item *item, int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_ActionId id;
    if (!FM_Projection_action(item, &id, &action)) return;
    (void)FM_Action_preview(id,
        index >= 0 && FM_Action_getOption(id, index, &option) == FM_Result_DONE ?
            option.key : FM_ACTION_NONE);
}

/* Stock closed the popup without committing: the preview gives the
 * committed value back. */
void FM_Projection_discarded(const struct x70_menu_item *item, int previous)
{
    struct FM_Action action;
    FM_ActionId id;
    (void)previous;
    if (FM_Projection_action(item, &id, &action))
        (void)FM_Action_preview(id, FM_ACTION_NONE);
}

/* A caption as text bytes: the option's own when it gives one, else the
 * resource it names. lib/resources resolves stock text, when the image has
 * it. */
extern const char *x70_resource_caption(unsigned int resource, int omit_icon)
    __attribute__((weak));

static void FM_Projection_caption(char *out, unsigned int size, const struct FM_Text *text)
{
    const char *source = text->utf8;
    unsigned int length = 0;
    if (text->resource && x70_resource_caption)
        source = x70_resource_caption(text->resource, 0);
    while (source && source[length] && length + 1 < size) ++length;
    if (source && source[length])
        while (length && ((unsigned char)source[length] & 0xc0u) == 0x80u) --length;
    if (source) memcpy(out, source, length);
    out[length] = 0;
}

/* A row of computed content: its label, as its node gives it. Stock asks for
 * a row's label as it draws it. */
const char *FM_Projection_labelText(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    FM_Projection_text.utf8[0] = 0;
    if (FM_Projection_node(item, &node))
        FM_Projection_caption(FM_Projection_text.utf8, sizeof FM_Projection_text.utf8, &node.label);
    return FM_Projection_text.utf8;
}

const char *FM_Projection_pageTitle(const struct x70_menu_item *page)
{
    return FM_Projection_labelText(FM_Projection_opener(page));
}

/* What stock draws a choice from when the option names artwork: the caption
 * and the artwork, as one text resource lib/menu hands to stock. The
 * resource's address is the id stock holds. */
struct FM_Projection_artwork {
    struct x70_text_resource resource;
    const struct x70_menu_item *item;
    unsigned int index;
    unsigned int asked;          /* when it was last asked for; 0 is never */
    char caption[sizeof ((struct FM_Text *)0)->utf8];
};

static struct FM_Projection_artwork FM_Projection_artworks[FM_PROJECTION_ARTWORK_LIMIT];
static unsigned int FM_Projection_artworkAsked;

static const char *FM_Projection_artworkText(const struct x70_text_resource *resource)
{
    return ((const struct FM_Projection_artwork *)resource)->caption;
}

static struct FM_Projection_artwork *FM_Projection_artwork(const struct x70_menu_item *item,
                                                           unsigned int index)
{
    struct FM_Projection_artwork *oldest = &FM_Projection_artworks[0];
    unsigned int i;
    ++FM_Projection_artworkAsked;
    for (i = 0; i < FM_PROJECTION_ARTWORK_LIMIT; ++i) {
        struct FM_Projection_artwork *slot = &FM_Projection_artworks[i];
        if (slot->item == item && slot->index == index) {
            slot->asked = FM_Projection_artworkAsked;
            return slot;
        }
        if (slot->asked < oldest->asked) oldest = slot;
    }
    oldest->item = item;
    oldest->index = index;
    oldest->asked = FM_Projection_artworkAsked;
    oldest->resource.magic = X70_TEXT_RESOURCE_MAGIC;
    oldest->resource.text_fn = FM_Projection_artworkText;
    return oldest;
}

/* The resource of choice `index` when its option names artwork, else null:
 * lib/menu then draws the choice the way it draws any other. A check reads
 * it here; the record names its address as the id. */
const struct x70_text_resource *FM_Projection_choiceArtwork(const struct x70_menu_item *item,
                                                            unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    struct FM_Projection_artwork *slot;
    FM_ActionId id;
    if (!FM_Projection_action(item, &id, &action) ||
        FM_Action_getOption(id, (int)index, &option) != FM_Result_DONE ||
        option.artwork.kind == FM_IconKind_NONE) return 0;
    slot = FM_Projection_artwork(item, index);
    FM_Projection_caption(slot->caption, sizeof slot->caption, &option.caption);
    slot->resource.icon = option.artwork.value;
    slot->resource.indent = FM_PROJECTION_CHOICE_INDENT;
    slot->resource.fit_width = FM_PROJECTION_CHOICE_FIT;
    return &slot->resource;
}

unsigned int FM_Projection_choiceResource(const struct x70_menu_item *item, unsigned int index)
{
    /* The id stock holds is the resource's address in the mod region. */
    const struct x70_text_resource *resource = FM_Projection_choiceArtwork(item, index);
    return resource ? (unsigned int)(uintptr_t)resource : 0;
}

unsigned int FM_Projection_iconResource(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    return FM_Projection_node(item, &node) ? node.icon.value : 0;
}

/* Closes stock's menu and every interface showing the tree over it, or the
 * presenter's menu over live view when stock's is not open (lib/menu). */
enum FM_Result FM_Menu_close(void)
{
    return x70_menu_close() == 0 ? FM_Result_DONE : FM_Result_REJECTED;
}

/* Every record the build wrote, ended by null (records.c): its
 * FM_projectionRecordCount records in the order of the node each stands for.
 * A record names its node's number in tree_node; a computed row's names its
 * list's, and the list's records follow the order of their places. */
extern const struct x70_menu_item *const FM_projectionRecords[];
extern const uint16_t FM_projectionRecordCount;

/* Whether `item`, a record of node `node`'s number, is the one that stands
 * for it: a computed row's record stands for the list's child at its place;
 * every other one for the node its tree_node names. */
static int FM_Projection_standsFor(const struct x70_menu_item *item, FM_MenuId node)
{
    FM_MENU_MODEL_VISIT();
    return item->context ? FM_Projection_rowNode(item) == node : (FM_MenuId)item->tree_node == node;
}

/* The tree asks for a record each time it reads a declared node, and
 * re-entering the menu reads every node again: the records are found by
 * halving, and only those of the node's own number are read. */
const struct x70_menu_item *FM_Projection_record(FM_MenuId node)
{
    const unsigned int number = FM_Id_number(node);
    unsigned int low = 0, high = FM_projectionRecordCount;
    while (low < high) {
        const unsigned int middle = low + (high - low) / 2;
        FM_MENU_MODEL_VISIT();
        if (FM_Id_number((FM_MenuId)FM_projectionRecords[middle]->tree_node) < number)
            low = middle + 1;
        else high = middle;
    }
    for (; low < FM_projectionRecordCount &&
         FM_Id_number((FM_MenuId)FM_projectionRecords[low]->tree_node) == number; ++low)
        if (FM_Projection_standsFor(FM_projectionRecords[low], node)) return FM_projectionRecords[low];
    return 0;
}

int FM_ModMenu_rootShown(FM_MenuId root)
{
    const struct x70_menu_item *record;
    /* Asked for every root the menu reads: nothing hidden needs no record. */
    if (!FM_Menu_anyFeatureHidden()) return 1;
    record = FM_Projection_record(root);
    return !record || x70_menu_item_shown_by_feature(record);
}

/* 1 when the record's row is one a labeled group lists: the tree lists such a
 * group as one child, its heading and its rows together, so where stock's
 * table gives the page's order the rows' own records are read past. */
int FM_Projection_listedByGroup(const struct x70_menu_item *item)
{
    unsigned int number = item ? FM_Id_number((FM_MenuId)item->tree_node) : 0;
    while (number >= FM_ID_MOD_FIRST && number - FM_ID_MOD_FIRST < FM_modMenuNodeCount) {
        const unsigned int parent = FM_modMenuNodes[number - FM_ID_MOD_FIRST].parent;
        if (parent < FM_ID_MOD_FIRST || parent - FM_ID_MOD_FIRST >= FM_modMenuNodeCount ||
            FM_modMenuNodes[parent - FM_ID_MOD_FIRST].kind != FM_MenuKind_GROUP) return 0;
        /* Only a group with a label has a record: its heading row. */
        if (FM_Projection_record(FM_Id_make((uint16_t)parent, 0))) return 1;
        number = parent;
    }
    return 0;
}

/* Whether the page itself lists a computed row or link. A nested page
 * owns its own layout, so its rows do not affect the parent's stock table. */
static int FM_Projection_holdsComputed(FM_MenuId page)
{
    const unsigned int number = FM_Id_number(page);
    unsigned int index;
    for (index = 0; index < FM_modMenuNodeCount; ++index) {
        const struct FM_ModMenuNode *node = &FM_modMenuNodes[index];
        unsigned int parent;
        if (node->kind != FM_MOD_MENU_ROWS && node->kind != FM_MenuKind_LINK) continue;
        parent = node->parent;
        while (parent >= FM_ID_MOD_FIRST && parent - FM_ID_MOD_FIRST < FM_modMenuNodeCount) {
            const struct FM_ModMenuNode *ancestor = &FM_modMenuNodes[parent - FM_ID_MOD_FIRST];
            if (parent == number) return 1;
            if (ancestor->kind == FM_MenuKind_PAGE) break;
            parent = ancestor->parent;
        }
    }
    return 0;
}

/* The body page that holds what stock lists under declared page `page`: the
 * record's own page, when lib/menu holds there a row the tree did not
 * write. A page with computed rows or a link is not listed this way. */
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page)
{
    const struct x70_menu_item *record = FM_Projection_record(page);
    const struct x70_menu_node *node;
    unsigned int number, index;
    if (!record) return FM_MENU_NONE;
    /* A record its mod wrote (RECORD) stands for a tree declared whole: what
     * that record's own page lists is for stock's menus alone. */
    if (record->visible != FM_Projection_visible) return FM_MENU_NONE;
    number = FM_Id_number(page);
    if (number < FM_ID_MOD_FIRST || number - FM_ID_MOD_FIRST >= FM_modMenuNodeCount)
        return FM_MENU_NONE;
    if (FM_Projection_holdsComputed(page)) return FM_MENU_NONE;
    node = x70_menu_item_node(record);
    if (!node || !node->children_18) return FM_MENU_NONE;
    for (index = 0; index < FM_PROJECTION_ROW_LIMIT; ++index) {
        const struct x70_menu_item *item;
        if (node->children_18[index].key == X70_MENU_CHILD_END_KEY &&
            !node->children_18[index].node) return FM_MENU_NONE;
        item = x70_menu_row_item(node, index);
        if (item && !item->tree_node)
            return FM_Projection_stockPage ? FM_Projection_stockPage(node) : FM_MENU_NONE;
    }
    return FM_MENU_NONE;
}

const struct x70_menu_choices FM_Projection_choices = {
    .count = FM_Projection_count,
    .label = FM_Projection_label,
    .current = FM_Projection_current,
    .apply = FM_Projection_apply,
    .allowed = FM_Projection_allowed,
    .commit = FM_Projection_commit,
};

/* Set when a command run from stock's menu asks to leave its page. */
static int FM_Projection_backRequested;

/* The command's row answers with BACK (FM_Projection_activate). */
static void FM_Projection_back(void)
{
    FM_Projection_backRequested = 1;
}
FM_ON(FM_MenuBack, FM_Projection_back);

int FM_Projection_activate(const struct x70_menu_item *item, int event)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    (void)event;
    FM_Projection_backRequested = 0;
    if (!FM_Projection_node(item, &node)) return 0;
    /* A row of computed content that is a value opens its chooser, or a page
     * the shared page: stock still descends into it. A
     * command, or a row that only shows text, runs in place. */
    if (item->context && (node.kind == FM_MenuKind_VALUE || node.kind == FM_MenuKind_PAGE))
        return node.status == FM_MenuStatus_ENABLED ? -1 : 0;
    if (node.action != FM_ACTION_NONE &&
        FM_Action_get(node.action, &action) == FM_Result_DONE && action.enabled)
        (void)FM_Action_apply(node.action, FM_ACTION_NONE);
    return FM_Projection_backRequested ? X70_MENU_KEY_TO_STOCK(9) : 0;
}

const char *FM_Projection_valueText(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    FM_Projection_text.utf8[0] = 0;
    if (!FM_Projection_node(item, &node)) return FM_Projection_text.utf8;
    FM_Projection_text = node.value;
    /* A computed value that writes no text of its own shows its option. */
    if (item->context && node.kind == FM_MenuKind_VALUE && !node.value.utf8[0]) {
        struct FM_ActionOption option;
        const int current = FM_Projection_current(item);
        if (current >= 0 && FM_Action_getOption(node.action, current, &option) == FM_Result_DONE)
            FM_Projection_caption(FM_Projection_text.utf8, sizeof FM_Projection_text.utf8, &option.caption);
    }
    return FM_Projection_text.utf8;
}

/* A row's value artwork: a node whose text function names a resource shows
 * that, and no text (the SURROUND VIEW row shows its option's pictogram). */
unsigned int FM_Projection_valueResource(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    return FM_Projection_node(item, &node) ? node.value.resource : 0;
}

/* Whether `page` is a page the build wrote a record for, which stock can
 * list: its record names the page itself. */
static int FM_Projection_declaredPage(FM_MenuId page)
{
    const struct x70_menu_item *record = FM_Projection_record(page);
    return record && record->page && (FM_MenuId)record->tree_node == page;
}

int FM_Projection_visible(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    if (!FM_Projection_node(item, &node) || node.status == FM_MenuStatus_HIDDEN) return 0;
    /* A computed list has a second record at each place, which opens the
     * shared page, or one record that also runs the row's command. */
    if (item->open_page) return item->activate || node.kind == FM_MenuKind_PAGE;
    /* A page row opens a page stock can list only when the build wrote that
     * page's record; a page computed while the camera runs is left out. */
    return node.kind != FM_MenuKind_PAGE || FM_Projection_declaredPage(node.id);
}

int FM_Projection_disabled(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    if (!FM_Projection_node(item, &node)) return 1;
    if (node.status != FM_MenuStatus_ENABLED) return 1;
    return node.action != FM_ACTION_NONE &&
        (FM_Action_get(node.action, &action) != FM_Result_DONE || !action.enabled);
}
