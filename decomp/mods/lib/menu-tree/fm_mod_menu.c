/* Merge the declared trees into the pages of the linked body. */
#include "fm_mod_menu.h"
#include "fm_menu_revision.h"
#include "fm_menu_body.h"
#include "fm_menu_selection.h"
#include "fm_menu_model_cost.h"
#include <string.h>

#ifdef FM_MENU_MODEL_COST
unsigned int FM_MenuModel_rowsVisited;
#endif

#if FM_MENU_HAS_BODY
__attribute__((weak))
const struct FM_ModMenuRootPage *FM_ModMenu_rootPages(unsigned int *count)
{
    *count = 0;
    return 0;
}

static FM_MenuId FM_ModMenu_resolveRootAnchor(FM_MenuId id)
{
    unsigned int count, index;
    const unsigned int number = FM_Id_number(id);
    if (FM_Id_item(id) || number < FM_ID_ANCHOR_FIRST ||
        number >= FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_COUNT) return id;
    const struct FM_ModMenuRootPage *pages = FM_ModMenu_rootPages(&count);
    for (index = 0; index < count; ++index)
        if (id == FM_Menu_placeId(pages[index].anchor)) return pages[index].page;
    return id;
}

/* A body without the projection lists no pages from stock's tables. */
__attribute__((weak))
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page)
{
    (void)page;
    return FM_MENU_NONE;
}

__attribute__((weak))
int FM_ModMenu_bodyRow(FM_MenuId parent, FM_MenuId root)
{
    (void)parent;
    (void)root;
    return -1;
}

__attribute__((weak))
int FM_ModMenu_rootShown(FM_MenuId root)
{
    (void)root;
    return 1;
}

#endif

/* A body without the projection draws no artwork for a node of its own. */
__attribute__((weak))
void FM_ModMenu_bodyIcon(FM_MenuId node, struct FM_Icon *out)
{
    (void)node;
    (void)out;
}

__attribute__((weak)) unsigned int FM_ModMenu_bodySetting(FM_MenuId node) { (void)node; return 0; }

#if FM_MENU_HAS_BODY
/* Where each tree attached to a stock node landed: before child `boundary`
 * of `parent`. A replacing tree's boundary is the row it takes, and the row
 * is left out of the list. A tree the provider inside lists itself (stock's
 * page holds its record) has no boundary: it is where that page has it.
 * Resolved for each menu revision while the menu is closed, and again when
 * it opens, which holds until it closes. Stock's pages list a record only once it is bound, which
 * can be after the menu is first read (at boot), so a placement read before
 * would list that tree twice. */
#define FM_MOD_MENU_LISTED_INSIDE (-1)
static struct {
    FM_MenuId parent;
    uint16_t root;
    int16_t boundary;
    unsigned char replace;
} placed[FM_MOD_MENU_PLACED];
static int placedCount;
/* Zero until publication, then the resolved revision plus one or STALE.
 * Revisions are half an epoch, leaving the top two values free. While the
 * menu is open the placement made on entering it holds (FM_MOD_MENU_HELD):
 * an open page's revisions are value changes, which move no stock record,
 * and a backup's progress publishes one per frame. */
#define FM_MOD_MENU_STALE 0xfffffffeu
#define FM_MOD_MENU_HELD 0xffffffffu
static FM_MenuRevision resolvedRevision;

/* The declared pages stock lists through a body page (pages moved a row at
 * a time), found with the placements: asking the body walks its tables, and
 * the tree asks for every node it reads. */
#define FM_MOD_MENU_BODIES 16
static struct {
    uint16_t page;
    FM_MenuId body;
} bodies[FM_MOD_MENU_BODIES];
static int bodyCount;
#endif

static FM_MenuId FM_ModMenu_modId(unsigned int number)
{
    return FM_Id_make((uint16_t)number, 0);
}

/* The record a number names, or null. */
static const struct FM_ModMenuNode *FM_ModMenu_record(unsigned int number)
{
    if (number < FM_ID_MOD_FIRST || number - FM_ID_MOD_FIRST >= FM_modMenuNodeCount) return 0;
    return &FM_modMenuNodes[number - FM_ID_MOD_FIRST];
}

/* The declared node an id names, or null. */
static const struct FM_ModMenuNode *FM_ModMenu_modNode(FM_MenuId id)
{
    const struct FM_ModMenuNode *node = FM_Id_item(id) ? 0 : FM_ModMenu_record(FM_Id_number(id));
    return node && node->kind != FM_MOD_MENU_ROWS ? node : 0;
}

static int FM_ModMenu_isPlaced(unsigned int root)
{
#if FM_MENU_HAS_BODY
    int index;
    for (index = 0; index < placedCount; ++index)
        if (placed[index].root == root) return 1;
#else
    (void)root;
#endif
    return 0;
}

/* The tree declared to take the place of stock row `row` (REPLACE): tree
 * `root` when it is one, or with FM_MENU_NONE the first one placed. */
static FM_MenuId FM_ModMenu_replacer(FM_MenuId row, FM_MenuId root)
{
    unsigned int index;
    /* Only a stock row's anchor id is taken: a declared node never is. */
    if (FM_Id_item(row) || FM_Id_number(row) < FM_ID_ANCHOR_FIRST ||
        FM_Id_number(row) >= FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_COUNT) return FM_MENU_NONE;
    for (index = 0; index < FM_modMenuAttachmentCount; ++index) {
        const struct FM_ModMenuAttachment *attachment = &FM_modMenuAttachments[index];
        const FM_MenuId tree = FM_ModMenu_modId(attachment->root);
        FM_MENU_MODEL_VISIT();
        if (attachment->place == FM_MOD_MENU_REPLACE &&
            FM_Menu_placeId((enum FM_StockMenuPlace)attachment->anchor) == row &&
            (root == FM_MENU_NONE ? FM_ModMenu_isPlaced(attachment->root) : tree == root))
            return tree;
    }
    return FM_MENU_NONE;
}

FM_MenuId FM_ModMenu_linkTo(FM_MenuId page, FM_MenuId target)
{
    const struct FM_ModMenuNode *node = FM_ModMenu_modNode(page);
    unsigned int index;
    if (!node) return FM_MENU_NONE;
    if (node->kind == FM_MenuKind_LINK)
        return FM_ModMenu_modId(node->ref) == target ||
            FM_ModMenu_replacer(FM_ModMenu_modId(node->ref), target) != FM_MENU_NONE ? page : FM_MENU_NONE;
    for (index = 0; index < node->child_count; ++index) {
        FM_MenuId link = FM_ModMenu_linkTo(FM_ModMenu_modId(node->first_child + index), target);
        if (link != FM_MENU_NONE) return link;
    }
    return FM_MENU_NONE;
}

/* The row of a node table that belongs to node `number`, or null. The build
 * writes each table in node order with at most one row per node, and every
 * row starts with its node's number (fm_mod_menu.h), so the row is found by
 * halving: re-entering the menu reads every node, and each read asks these
 * tables several times. */
static const void *FM_ModMenu_tableRow(const void *table, unsigned int count,
                                       unsigned int size, unsigned int number)
{
    const unsigned char *rows = table;
    unsigned int low = 0, high = count;
    while (low < high) {
        const unsigned int middle = low + (high - low) / 2;
        const unsigned int node = *(const uint16_t *)(const void *)(rows + middle * size);
        FM_MENU_MODEL_VISIT();
        if (node == number) return rows + middle * size;
        if (node < number) low = middle + 1;
        else high = middle;
    }
    return 0;
}

/* The ROWS a number names, or null. */
static const struct FM_ModMenuRows *FM_ModMenu_rowsAt(unsigned int number)
{
    return FM_ModMenu_tableRow(FM_modMenuRows, FM_modMenuRowsCount, sizeof FM_modMenuRows[0], number);
}

/* The ROWS a computed row's id belongs to, or null. */
static const struct FM_ModMenuRows *FM_ModMenu_computed(FM_MenuId id)
{
    return FM_Id_item(id) ? FM_ModMenu_rowsAt(FM_Id_number(id)) : 0;
}

#if FM_MENU_HAS_BODY
static int FM_ModMenu_isMod(FM_MenuId id)
{
    return FM_ModMenu_modNode(id) || FM_ModMenu_computed(id);
}

/* A declared node's own callbacks, or null. */
static const struct FM_ModMenuHooks *FM_ModMenu_hooks(FM_MenuId id)
{
    if (FM_Id_item(id)) return 0;
    return FM_ModMenu_tableRow(FM_modMenuHooks, FM_modMenuHookCount, sizeof FM_modMenuHooks[0],
                               FM_Id_number(id));
}

static void FM_ModMenu_resolve(void);

static void FM_ModMenu_place(void)
{
    if (resolvedRevision != FM_MOD_MENU_HELD && resolvedRevision != FM_Menu_revision() + 1u)
        FM_ModMenu_resolve();
}

/* The body page a declared page's rows come from, when it has one. */
static FM_MenuId FM_ModMenu_pageBody(FM_MenuId id)
{
    int index;
    if (FM_Id_item(id)) return FM_MENU_NONE;
    FM_ModMenu_place();
    for (index = 0; index < bodyCount; ++index)
        if (bodies[index].page == FM_Id_number(id)) return bodies[index].body;
    return FM_MENU_NONE;
}

/* The declared page whose rows a body page lists, or none. */
static FM_MenuId FM_ModMenu_pageOfBody(FM_MenuId body)
{
    int index;
    if (body == FM_MENU_NONE) return FM_MENU_NONE;
    FM_ModMenu_place();
    for (index = 0; index < bodyCount; ++index)
        if (bodies[index].body == body) return FM_ModMenu_modId(bodies[index].page);
    return FM_MENU_NONE;
}

#endif

static int FM_ModMenu_rowCount(const struct FM_ModMenuRows *rows, uint32_t parent)
{
    int count = rows->count(parent);
    return count > 0 ? count : 0;
}

static FM_MenuId FM_ModMenu_rowId(const struct FM_ModMenuRows *rows, uint32_t parent, int index)
{
    uint32_t item = rows->item ? rows->item(parent, index) : (uint32_t)index + 1u;
    return item && item <= 0xffffu ? FM_Id_make(rows->node, (uint16_t)item) : FM_MENU_NONE;
}

FM_MenuId FM_ModMenu_computedRow(FM_MenuId list, int index)
{
    const struct FM_ModMenuRows *rows = FM_ModMenu_rowsAt(FM_Id_number(list));
    if (!rows || index < 0) return FM_MENU_NONE;
    return index < FM_ModMenu_rowCount(rows, FM_Id_item(list)) ?
        FM_ModMenu_rowId(rows, FM_Id_item(list), index) : FM_MENU_NONE;
}

/* A declared node's children, with each ROWS among them standing for its rows. */
static int FM_ModMenu_declaredCount(const struct FM_ModMenuNode *node)
{
    int index, count = 0;
    for (index = 0; index < node->child_count; ++index) {
        unsigned int number = node->first_child + (unsigned int)index;
        count += FM_ModMenu_record(number)->kind == FM_MOD_MENU_ROWS ? FM_ModMenu_rowCount(FM_ModMenu_rowsAt(number), 0) : 1;
    }
    return count;
}

#if FM_MENU_HAS_BODY
static FM_MenuId FM_ModMenu_declaredChild(const struct FM_ModMenuNode *node, int wanted)
{
    int index;
    for (index = 0; index < node->child_count; ++index) {
        unsigned int number = node->first_child + (unsigned int)index;
        if (FM_ModMenu_record(number)->kind == FM_MOD_MENU_ROWS) {
            const struct FM_ModMenuRows *rows = FM_ModMenu_rowsAt(number);
            int count = FM_ModMenu_rowCount(rows, 0);
            if (wanted < count) return FM_ModMenu_rowId(rows, 0, wanted);
            wanted -= count;
        } else if (wanted-- == 0) {
            return FM_ModMenu_modId(number);
        }
    }
    return FM_MENU_NONE;
}

static int FM_ModMenu_insideCount(FM_MenuId parent)
{
    struct FM_MenuNode node;
    if (FM_MenuBody_getNode(parent, &node) != FM_Result_DONE) return -1;
    return node.child_count;
}

/* 1 when the provider inside lists tree `root` among `parent`'s children. */
static int FM_ModMenu_listedInside(FM_MenuId parent, unsigned int root)
{
    const FM_MenuId id = FM_ModMenu_modId(root);
    int index, count = FM_ModMenu_insideCount(parent);
    for (index = 0; index < count; ++index)
        if (FM_MenuBody_getChildId(parent, index) == id) return 1;
    return 0;
}

/* The top page of the provider inside that lists tree `root`, or none.
 * ponytail: top pages only, which is where stock's pages hold records. */
static FM_MenuId FM_ModMenu_listingPage(unsigned int root)
{
    const FM_MenuId top = FM_MenuBody_getRootId();
    int index, count = FM_ModMenu_insideCount(top);
    for (index = 0; index < count; ++index) {
        const FM_MenuId page = FM_MenuBody_getChildId(top, index);
        if (FM_ModMenu_listedInside(page, root)) return page;
    }
    return FM_MENU_NONE;
}

/* Place every attached tree at the first of its anchors the body maps. */
static void FM_ModMenu_resolve(void)
{
    unsigned int index, rootCount;
    const FM_MenuId root = FM_MenuBody_getRootId();
    const struct FM_ModMenuRootPage *rootPages = FM_ModMenu_rootPages(&rootCount);
    placedCount = 0;
    bodyCount = 0;
    resolvedRevision = FM_Menu_revision() + 1u;
    for (index = 0; index < FM_modMenuNodeCount && bodyCount < FM_MOD_MENU_BODIES; ++index) {
        const unsigned int number = (unsigned int)FM_ID_MOD_FIRST + index;
        FM_MenuId body;
        if (FM_modMenuNodes[index].kind != FM_MenuKind_PAGE) continue;
        body = FM_ModMenu_bodyPage(FM_ModMenu_modId(number));
        if (body == FM_MENU_NONE) continue;
        bodies[bodyCount].page = (uint16_t)number;
        bodies[bodyCount].body = body;
        ++bodyCount;
    }
    for (index = 0; index < rootCount && placedCount < FM_MOD_MENU_PLACED; ++index) {
        const struct FM_ModMenuRootPage *entry = &rootPages[index];
        const struct FM_ModMenuNode *node = FM_ModMenu_modNode(entry->page);
        const int count = FM_ModMenu_insideCount(root);
        int boundary;
        if (!node || node->kind != FM_MenuKind_PAGE || node->parent || count < 0 ||
            FM_ModMenu_isPlaced(FM_Id_number(entry->page)) ||
            FM_ModMenu_listedInside(root, FM_Id_number(entry->page))) continue;
        for (boundary = 0; boundary < count; ++boundary)
            if (FM_MenuBody_getChildId(root, boundary) == FM_Menu_placeId(entry->before))
                break;
        placed[placedCount].root = FM_Id_number(entry->page);
        placed[placedCount].parent = root;
        placed[placedCount].boundary = (int16_t)boundary;
        placed[placedCount++].replace = 0;
    }
    for (index = 0; index < FM_modMenuAttachmentCount &&
         placedCount < FM_MOD_MENU_PLACED; ++index) {
        const struct FM_ModMenuAttachment *attachment = &FM_modMenuAttachments[index];
        FM_MenuId anchor = FM_Menu_placeId((enum FM_StockMenuPlace)attachment->anchor);
        FM_MenuId parent = anchor;
        int boundary, replace = attachment->place == FM_MOD_MENU_REPLACE;
        if (FM_ModMenu_isPlaced(attachment->root)) continue;
        if (attachment->place != FM_MOD_MENU_IN) {
            parent = FM_MenuBody_getParentId(anchor);
            /* Where stock's page holds a replacing tree's record in the
             * row's place, the row has no parent: the tree is where that
             * page lists it. */
            if (parent == FM_MENU_NONE && replace) parent = FM_ModMenu_listingPage(attachment->root);
            if (parent == FM_MENU_NONE) continue;
        }
        if (FM_ModMenu_insideCount(parent) < 0) continue;
        if (FM_ModMenu_listedInside(parent, attachment->root)) {
            boundary = FM_MOD_MENU_LISTED_INSIDE;
            replace = 0;
        } else if (attachment->place != FM_MOD_MENU_IN) {
            const int count = FM_ModMenu_insideCount(parent);
            for (boundary = 0; boundary < count; ++boundary)
                if (FM_MenuBody_getChildId(parent, boundary) == anchor) break;
            if (boundary >= count) continue;
            /* A hidden feature's replacement leaves stock's row in place. */
            if (replace && !FM_ModMenu_rootShown(FM_ModMenu_modId(attachment->root))) continue;
            /* A replacing tree takes the row's place; a tree attached after
             * it starts at the next child. */
            if (!replace) ++boundary;
        } else if ((boundary = FM_ModMenu_bodyRow(parent, FM_ModMenu_modId(attachment->root))) >= 0) {
            replace = 1; /* the page has a row for this tree already */
        } else {
            boundary = FM_ModMenu_insideCount(anchor);
        }
        placed[placedCount].parent = parent;
        placed[placedCount].root = attachment->root;
        placed[placedCount].boundary = (int16_t)boundary;
        placed[placedCount].replace = (unsigned char)replace;
        ++placedCount;
    }
}

static int FM_ModMenu_placedAt(FM_MenuId parent)
{
    int index, count = 0;
    FM_ModMenu_place();
    for (index = 0; index < placedCount; ++index)
        if (placed[index].parent == parent &&
            placed[index].boundary != FM_MOD_MENU_LISTED_INSIDE) ++count;
    return count;
}

/* The stock rows of `parent` a placed tree takes the place of. Several
 * replacing trees can share one boundary; they take one stock row's place
 * between them (FM_ModMenu_mergedChild suppresses that row once). */
static int FM_ModMenu_replacedAt(FM_MenuId parent)
{
    int index, other, count = 0;
    FM_ModMenu_place();
    for (index = 0; index < placedCount; ++index) {
        int seen = 0;
        if (placed[index].parent != parent || !placed[index].replace) continue;
        for (other = 0; other < index; ++other)
            if (placed[other].parent == parent && placed[other].replace &&
                placed[other].boundary == placed[index].boundary)
                seen = 1;
        count += !seen;
    }
    return count;
}

/* Child `index` of a page of the provider inside, with the trees placed on
 * it merged in: each tree comes before the inside child at its boundary, and
 * trees at one boundary keep the order they were declared in. A boundary a
 * replacing tree took lists that tree in place of the inside child. */
static FM_MenuId FM_ModMenu_mergedChild(FM_MenuId parent, int index)
{
    int count, step, entry, at = 0;
    if (!FM_ModMenu_placedAt(parent)) return FM_MenuBody_getChildId(parent, index);
    count = FM_ModMenu_insideCount(parent);
    for (step = 0; step <= count; ++step) {
        int replaced = 0;
        for (entry = 0; entry < placedCount; ++entry)
            if (placed[entry].parent == parent && placed[entry].boundary == step &&
                placed[entry].replace)
                replaced = 1;
        for (entry = 0; entry < placedCount; ++entry) {
            if (placed[entry].parent != parent || placed[entry].boundary != step) continue;
            if (at++ == index) return FM_ModMenu_modId(placed[entry].root);
        }
        if (step < count && !replaced && at++ == index)
            return FM_MenuBody_getChildId(parent, step);
    }
    return FM_MENU_NONE;
}

#endif

/* What a link to `target` reaches: a stock row a placed tree took the place
 * of (REPLACE) is that tree's root, which stock lists where the row was. */
static FM_MenuId FM_ModMenu_reached(FM_MenuId target)
{
#if FM_MENU_HAS_BODY
    /* Projection can read a declared link before the body publishes. */
    if (!resolvedRevision) return target;
    FM_ModMenu_place();
    const FM_MenuId tree = FM_ModMenu_replacer(target, FM_MENU_NONE);
    if (tree != FM_MENU_NONE) return tree;
#endif
    return target;
}

/* A build without a language pack (decomp/mods/locales), and a host test,
 * show every text in the declared English. */
__attribute__((weak))
const char *FM_ModMenu_label(unsigned int index)
{
    (void)index;
    return 0;
}

/* lib/actions' fm_mod_action.c translates runtime text; a host test that
 * links menu-tree without it keeps the English. */
__attribute__((weak))
void FM_Text_translateRuntime(struct FM_Text *text)
{
    (void)text;
}

static void FM_ModMenu_copyText(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

static void FM_ModMenu_describe(FM_MenuId id, const struct FM_ModMenuNode *node, struct FM_MenuNode *out)
{
    const unsigned int number = FM_Id_number(id);
    const struct FM_ModMenuText *text;
    const struct FM_ModMenuHooks *hooks;
    const struct FM_ModMenuViews *views;
    out->kind = (enum FM_MenuKind)node->kind;
    out->child_count = FM_ModMenu_declaredCount(node);
    if (node->kind == FM_MenuKind_LINK) {
        out->target = FM_ModMenu_reached(FM_ModMenu_modId(node->ref));
    } else if (node->kind == FM_MenuKind_VALUE || node->kind == FM_MenuKind_COMMAND) {
        struct FM_Action action;
        out->action = FM_Id_make(node->ref, 0);
        if (FM_Action_describe(out->action, &action) == FM_Result_DONE) {
            out->label = action.label;
            out->icon = action.icon;
        }
    }
    if (node->label) {
        const char *translated = FM_ModMenu_label(number - FM_ID_MOD_FIRST);
        FM_ModMenu_copyText(&out->label, translated ? translated : node->label);
    }
    text = FM_ModMenu_tableRow(FM_modMenuTexts, FM_modMenuTextCount, sizeof FM_modMenuTexts[0], number);
    /* A callback's text is runtime text (FM_N): a summary that copies a
     * choice's caption shows it as the choice does. */
    if (text && text->text) {
        text->text(&out->value);
        FM_Text_translateRuntime(&out->value);
    }
    if (text && text->label) {
        text->label(&out->label);
        FM_Text_translateRuntime(&out->label);
    }
    hooks = FM_ModMenu_tableRow(FM_modMenuHooks, FM_modMenuHookCount, sizeof FM_modMenuHooks[0], number);
    if (hooks) {
#if FM_MENU_HAS_FEATURES
        if (hooks->feature && fm_feature_hidden(FM_modMenuFeatureKeys[hooks->feature - 1]))
            out->status = FM_MenuStatus_HIDDEN;
        else
#endif
        if (hooks->status) out->status = hooks->status();
        if (hooks->icon) hooks->icon(&out->icon);
    }
    views = FM_ModMenu_tableRow(FM_modMenuViews, FM_modMenuViewsCount, sizeof FM_modMenuViews[0], number);
    if (views) {
        out->item_view = views->item_view;
        out->detail_view = views->detail_view;
    }
}

enum FM_Result FM_ModMenu_ownNode(FM_MenuId id, struct FM_MenuNode *out)
{
    const struct FM_ModMenuNode *node = FM_ModMenu_modNode(id);
    const struct FM_ModMenuRows *rows = FM_ModMenu_computed(id);
    if (!out || (!node && !rows)) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->action = FM_ACTION_NONE;
    out->target = FM_MENU_NONE;
    if (node) {
        FM_ModMenu_describe(id, node, out);
    } else {
        /* The mod says what the row is; a row it calls a page or group has
         * rows of its own from the same functions. */
        rows->describe(FM_Id_item(id), out);
        /* The mod names a declared action as it is declared. Under this
         * row it is the action for this row's item: the handle goes into
         * its id here, so neither the mod nor a consumer takes ids apart. */
        if (out->action != FM_ACTION_NONE && !FM_Id_item(out->action) &&
            FM_Id_number(out->action) >= FM_ID_MOD_FIRST &&
            FM_Id_number(out->action) <= FM_ID_MOD_LAST)
            out->action = FM_Id_make(FM_Id_number(out->action), FM_Id_item(id));
        out->child_count = out->kind == FM_MenuKind_PAGE || out->kind == FM_MenuKind_GROUP ?
            FM_ModMenu_rowCount(rows, FM_Id_item(id)) : 0;
    }
    if (!node && out->icon.kind == FM_IconKind_NONE && out->action != FM_ACTION_NONE) {
        struct FM_Action action;
        if (FM_Action_describe(out->action, &action) == FM_Result_DONE) out->icon = action.icon;
    }
    if (out->icon.kind == FM_IconKind_NONE) FM_ModMenu_bodyIcon(id, &out->icon);
    out->id = id;
    return FM_Result_DONE;
}

#if FM_MENU_HAS_BODY
enum FM_Result FM_ModMenu_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    id = FM_ModMenu_resolveRootAnchor(id);
    const struct FM_ModMenuNode *node = FM_ModMenu_modNode(id);
    if (!out) return FM_Result_REJECTED;
    if (!node && !FM_ModMenu_computed(id)) {
        if (FM_ModMenu_record(FM_Id_number(id)) ||
            FM_MenuBody_getNode(id, out) != FM_Result_DONE) return FM_Result_REJECTED;
        out->child_count += FM_ModMenu_placedAt(id) - FM_ModMenu_replacedAt(id);
        return FM_Result_DONE;
    }
    if (FM_ModMenu_ownNode(id, out) != FM_Result_DONE) return FM_Result_REJECTED;
    /* A tree whose feature is hidden is hidden wherever it is listed: placed
     * here, by the stock page that holds its record, or through a link. */
    if (node && !node->parent && !FM_ModMenu_rootShown(id)) out->status = FM_MenuStatus_HIDDEN;
    if (node && node->kind == FM_MenuKind_LINK && out->status != FM_MenuStatus_HIDDEN) {
        /* A link shows only what it reaches: a target this body does not
         * have (a stock row anchor its tables lack) or one that is hidden
         * leaves nothing to open, so the link is hidden too. A link never
         * targets another link, so this reads one level. */
        struct FM_MenuNode target;
        if (FM_ModMenu_getNode(out->target, &target) != FM_Result_DONE ||
            target.status == FM_MenuStatus_HIDDEN)
            out->status = FM_MenuStatus_HIDDEN;
    }
    if (node && node->kind == FM_MenuKind_PAGE) {
        /* A page stock lists through a body page has that page's rows. */
        const FM_MenuId body = FM_ModMenu_pageBody(id);
        struct FM_MenuNode listed;
        if (body != FM_MENU_NONE &&
            FM_MenuBody_getNode(body, &listed) == FM_Result_DONE)
            out->child_count = listed.child_count;
        /* A page that lists nothing and draws nothing of its own has nothing
         * to open: it is hidden, as stock leaves an empty page out (FUJIMOD
         * in a build with none of the mods that attach to it). */
        if (!out->child_count && !out->detail_view) out->status = FM_MenuStatus_HIDDEN;
    }
    return FM_Result_DONE;
}

FM_MenuId FM_ModMenu_getChildId(FM_MenuId parent, int index)
{
    parent = FM_ModMenu_resolveRootAnchor(parent);
    const struct FM_ModMenuNode *node = FM_ModMenu_modNode(parent);
    const struct FM_ModMenuRows *rows = FM_ModMenu_computed(parent);
    if (index < 0) return FM_MENU_NONE;
    if (node) {
        if (node->kind == FM_MenuKind_PAGE) {
            const FM_MenuId body = FM_ModMenu_pageBody(parent);
            if (body != FM_MENU_NONE)
                return FM_MenuBody_getChildId(body, index);
        }
        return FM_ModMenu_declaredChild(node, index);
    }
    if (rows)
        return index < FM_ModMenu_rowCount(rows, FM_Id_item(parent)) ?
            FM_ModMenu_rowId(rows, FM_Id_item(parent), index) : FM_MENU_NONE;
    if (FM_ModMenu_record(FM_Id_number(parent))) return FM_MENU_NONE;
    return FM_ModMenu_mergedChild(parent, index);
}

FM_MenuId FM_ModMenu_getParentId(FM_MenuId id)
{
    id = FM_ModMenu_resolveRootAnchor(id);
    const struct FM_ModMenuNode *node = FM_ModMenu_modNode(id);
    int index;
    if (FM_ModMenu_computed(id)) {
        const struct FM_ModMenuRows *rows = FM_ModMenu_computed(id);
        uint32_t parent = rows->parent ? rows->parent(FM_Id_item(id)) : 0;
        return parent && parent <= 0xffffu ? FM_Id_make(rows->node, (uint16_t)parent) :
            FM_ModMenu_modId(FM_ModMenu_record(rows->node)->parent);
    }
    if (!node) {
        FM_MenuId parent;
        if (FM_ModMenu_record(FM_Id_number(id))) return FM_MENU_NONE;
        parent = FM_MenuBody_getParentId(id);
        {
            const FM_MenuId page = FM_ModMenu_pageOfBody(parent);
            if (page != FM_MENU_NONE) return page;
        }
        return parent;
    }
    if (node->parent) return FM_ModMenu_modId(node->parent);
    FM_ModMenu_place();
    for (index = 0; index < placedCount; ++index)
        if (placed[index].root == FM_Id_number(id)) return placed[index].parent;
    /* The body can list an interface page directly at a native position. */
    return FM_MenuBody_getParentId(id);
}

FM_MenuId FM_ModMenu_getRootId(void)
{
    return FM_MenuBody_getRootId();
}

/* Opening the menu places the trees afresh, once the provider inside has
 * entered the root and so lists what its pages hold now; closing it drops
 * the placement. */
void FM_ModMenu_enter(FM_MenuId id)
{
    id = FM_ModMenu_resolveRootAnchor(id);
    if (FM_ModMenu_isMod(id)) {
        const FM_MenuId body = FM_ModMenu_pageBody(id);
        const struct FM_ModMenuHooks *hooks = FM_ModMenu_hooks(id);
        if (body != FM_MENU_NONE) FM_MenuBody_enter(body);
        if (hooks && hooks->enter) hooks->enter();
    } else FM_MenuBody_enter(id);
    if (id == FM_MenuBody_getRootId()) {
        FM_ModMenu_resolve();
        resolvedRevision = FM_MOD_MENU_HELD;
    }
}

void FM_ModMenu_leave(FM_MenuId id)
{
    id = FM_ModMenu_resolveRootAnchor(id);
    FM_MenuId body;
    const struct FM_ModMenuHooks *hooks;
    if (FM_ModMenu_isMod(id)) {
        body = FM_ModMenu_pageBody(id);
        hooks = FM_ModMenu_hooks(id);
        if (hooks && hooks->leave) hooks->leave();
        if (body != FM_MENU_NONE) FM_MenuBody_leave(body);
    } else FM_MenuBody_leave(id);
    if (id == FM_MenuBody_getRootId()) resolvedRevision = FM_MOD_MENU_STALE;
}

void FM_MenuBody_publish(void)
{
    resolvedRevision = FM_MOD_MENU_STALE;
    FM_ModMenu_publish();
}
#endif

FM_MenuViewFunction *FM_MenuView_function(FM_ViewId view)
{
    return view && view <= FM_menuViewCount ? *FM_menuViews[view - 1] : 0;
}
