#include "fm_menu.h"
#include "fm_mod_menu.h"
#include "fm_menu_selection.h"

/* Keep a function a tool calls by address, though no mod code names it. */
#if defined(__APPLE__)
/* The host check links no camera image, so it retains nothing by section. */
#define FM_MENU_TOOL_ENTRY(fn)
#else
#define FM_MENU_TOOL_ENTRY(fn) \
    static const void *const fm_menu_tool_entry_##fn \
    __attribute__((used, section(".x70mod.tool_entries"))) = (const void *)&(fn)
#endif

#if FM_MENU_HAS_BODY
static bool ready;

void FM_ModMenu_publish(void)
{
    ready = true;
    FM_Menu_advanceRevision();
}
#else
enum { ready = 0 };
#endif

static void FM_Menu_applyStatus(struct FM_MenuNode *node)
{
    if (node->status == FM_MenuStatus_HIDDEN) return;
    if (node->kind != FM_MenuKind_VALUE && node->kind != FM_MenuKind_COMMAND) return;
    if (!FM_Action_isEnabled(node->action))
        node->status = FM_MenuStatus_DISABLED;
}

FM_MenuId FM_Menu_getRootId(void)
{
    if (!ready) return FM_MENU_NONE;
    return FM_ModMenu_getRootId();
}

enum FM_Result FM_Menu_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    enum FM_Result result;

    if (!ready || !out) return FM_Result_REJECTED;
    result = FM_ModMenu_getNode(id, out);
    if (result == FM_Result_DONE) FM_Menu_applyStatus(out);
    return result;
}

FM_MenuId FM_Menu_getParentId(FM_MenuId id)
{
    if (!ready) return FM_MENU_NONE;
    return FM_ModMenu_getParentId(id);
}

/* A plain index goes to the provider as it is; a negative one counts from
 * the end of the parent's children. */
static FM_MenuId FM_Menu_childId(FM_MenuId parent, int index)
{
    struct FM_MenuNode node;

    if (!ready) return FM_MENU_NONE;
    if (index < 0) {
        if (FM_ModMenu_getNode(parent, &node) != FM_Result_DONE)
            return FM_MENU_NONE;
        index += node.child_count;
        if (index < 0) return FM_MENU_NONE;
    }
    return FM_ModMenu_getChildId(parent, index);
}

FM_MenuId FM_Menu_getChildId(FM_MenuId parent, int index)
{
    return FM_Menu_childId(parent, index);
}

enum FM_Result FM_Menu_getChildNode(FM_MenuId parent, int index,
                                    struct FM_MenuNode *out)
{
    FM_MenuId child = FM_Menu_childId(parent, index);

    if (child == FM_MENU_NONE || !out) return FM_Result_REJECTED;
    return FM_Menu_getNode(child, out);
}

static enum FM_MenuRead FM_Menu_readResult(FM_MenuRevision revision, enum FM_Result result)
{
    if (!FM_Menu_isCurrent(revision)) return FM_MenuRead_CHANGED;
    return result == FM_Result_DONE ? FM_MenuRead_OK : FM_MenuRead_UNSUPPORTED;
}

enum FM_MenuRead FM_Menu_readNode(struct FM_MenuRef ref, struct FM_MenuNode *out)
{
    if (ref.revision != FM_Menu_revision()) return FM_MenuRead_CHANGED;
    return FM_Menu_readResult(ref.revision, FM_Menu_getNode(ref.id, out));
}

enum FM_MenuRead FM_Menu_readChild(struct FM_MenuRef parent, int index,
                                  struct FM_MenuNode *out)
{
    if (parent.revision != FM_Menu_revision()) return FM_MenuRead_CHANGED;
    return FM_Menu_readResult(parent.revision, FM_Menu_getChildNode(parent.id, index, out));
}

/* Resolve into local storage using the revision carried by the reference. */
static enum FM_MenuRead FM_Menu_resolve(struct FM_MenuRef ref, struct FM_MenuNode *out,
                                        struct FM_MenuSelection *selection)
{
    enum FM_MenuRead result = FM_Menu_readNode(ref, out);
    unsigned int count = 0;
    if (result != FM_MenuRead_OK) return result;
    if (selection) selection->path[count] = ref.id;
    while (out->kind == FM_MenuKind_LINK) {
        const enum FM_MenuStatus status = out->status;
        const struct FM_Text label = out->label;
        const struct FM_Icon icon = out->icon;
        const struct FM_Text value = out->value;
        const uint16_t number = FM_Id_number(out->id);
        const FM_MenuId target = out->target;
        if (++count == FM_MENU_LINK_PATH) return FM_MenuRead_UNSUPPORTED;
        result = FM_Menu_readNode((struct FM_MenuRef){target, ref.revision}, out);
        if (result != FM_MenuRead_OK) return result;
        if (selection) selection->path[count] = target;
        if (status > out->status) out->status = status;
        /* A link with a value of its own (rows that share one page) keeps it. */
        if (value.resource || value.utf8[0]) out->value = value;
        if (label.utf8[0]) {
            out->label = label;
            if (number < FM_ID_MOD_FIRST || number > FM_ID_MOD_LAST ||
                icon.kind != FM_IconKind_NONE)
                out->icon = icon;
        }
    }
    if (selection) selection->path_count = count + 1u;
    return FM_Menu_readResult(ref.revision, FM_Result_DONE);
}

enum FM_MenuRead FM_Menu_readRow(struct FM_MenuRef ref, struct FM_MenuNode *out)
{
    return FM_Menu_resolve(ref, out, 0);
}

enum FM_MenuRead FM_Menu_readRowNow(FM_MenuId id, struct FM_MenuNode *out)
{
    enum FM_MenuRead read = FM_MenuRead_CHANGED;
    int tries;
    for (tries = 0; tries < FM_MENU_READ_TRIES && read == FM_MenuRead_CHANGED; ++tries)
        read = FM_Menu_readRow((struct FM_MenuRef){id, FM_Menu_revision()}, out);
    return read;
}

enum FM_Result FM_Menu_dispatch(struct FM_MenuRef ref, FM_MenuOperation *operation, void *context)
{
    struct FM_MenuSelection selected = {.ref = ref};
    if (!operation || !FM_Menu_beginSelection(ref.revision)) return FM_Result_REJECTED;
    const enum FM_MenuRead result = FM_Menu_resolve(ref, &selected.node, &selected);
    const bool enabled = result == FM_MenuRead_OK && selected.node.status == FM_MenuStatus_ENABLED;
    if (!FM_Menu_endSelection(ref.revision) || !enabled)
        return FM_Result_REJECTED;
    operation(&selected, context);
    return FM_Result_DONE;
}

int FM_Menu_getRows(FM_MenuId parent, struct FM_MenuRow *out, int capacity)
{
    struct FM_MenuNode node;
    int index, count = 0;

    if (!ready || !out || capacity < 0) return -1;
    if (FM_ModMenu_getNode(parent, &node) != FM_Result_DONE)
        return -1;
    for (index = 0; index < node.child_count; ++index) {
        struct FM_MenuNode child;
        const FM_MenuId id = FM_Menu_childId(parent, index);
        if (id == FM_MENU_NONE) continue;
        if (count >= capacity) return -1;
        if (FM_ModMenu_getNode(id, &child) != FM_Result_DONE)
            return -1;
        FM_Menu_applyStatus(&child);
        out[count].index = index;
        out[count].node = child;
        ++count;
    }
    return count;
}

/* A walkthrough reads a page's rows through this call. */
FM_MENU_TOOL_ENTRY(FM_Menu_getRows);

/* Nodes a menu interface has entered and not left: nonzero while it shows
 * the tree. */
static unsigned int entered;

void FM_Menu_enter(FM_MenuId node)
{
    ++entered;
    if (ready) FM_ModMenu_enter(node);
}

void FM_Menu_leave(FM_MenuId node)
{
    if (entered) --entered;
    if (ready) FM_ModMenu_leave(node);
}

int FM_Menu_presenting(void) { return entered != 0; }
