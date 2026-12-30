#include "internal.h"
#include "fm_menu.h"
#include "fm_mod_menu.h"
#include "fm_stock_names.h"
#include <string.h>

static bool mod_node(FM_MenuId id)
{
    return FM_Id_number(id) >= FM_ID_MOD_FIRST && FM_Id_number(id) <= FM_ID_MOD_LAST;
}

/* MY MENU never pins itself. The build names no node of an interface tree
 * (fm_declarations.py), so the subtree whose outermost mod node has no
 * declared reference is the interface's own; MY's anchor is checked too for
 * a body that maps one. */
static bool own_node(FM_MenuId id)
{
    if (id == FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU)) return true;
    if (!mod_node(id) || FM_ModMenu_reference(id)) return false;
    FM_MenuId parent;
    while (mod_node(parent = FM_Menu_getParentId(id))) id = parent;
    return FM_ModMenu_reference(id) == 0;
}

static FM_MenuId canonical(FM_MenuId id)
{
    /* The bound also rejects malformed cycles in body-provided links. */
    for (unsigned int hop = 0; hop < 16 && id != FM_MENU_NONE; ++hop) {
        if (own_node(id)) return FM_MENU_NONE;
        struct FM_MenuNode node;
        if (FM_Menu_getNode(id, &node) != FM_Result_DONE || node.status == FM_MenuStatus_HIDDEN)
            return FM_MENU_NONE;
        if (node.kind == FM_MenuKind_LINK) {
            id = node.target;
            continue;
        }
        if (node.kind == FM_MenuKind_PAGE || node.kind == FM_MenuKind_VALUE ||
            node.kind == FM_MenuKind_COMMAND) return id;
        break;
    }
    return FM_MENU_NONE;
}

static const char *declared_reference(FM_MenuId id)
{
    return FM_ModMenu_reference(id);
}

static bool named_reference(const char *reference)
{
    return reference && ((!strncmp(reference, "mod:", 4) && reference[4]) ||
                         (!strncmp(reference, "stock:", 6) && reference[6]));
}

FM_MenuId FM_MyMenu_resolve(const struct FM_MyMenuIdentity *provider, const char *reference)
{
    if (!named_reference(reference)) return FM_MENU_NONE;
    FM_MenuId id = FM_MENU_NONE;
    if (!strncmp(reference, "mod:", 4)) id = FM_ModMenu_named(reference);
    if (id == FM_MENU_NONE && provider && provider->resolve)
        id = provider->resolve(provider->context, reference);
    id = canonical(id);
    if (id != FM_MENU_NONE && provider && provider->pinnable &&
        !declared_reference(id) && !provider->pinnable(provider->context, id))
        return FM_MENU_NONE;
    return id;
}

const char *FM_MyMenu_name(const struct FM_MyMenuIdentity *provider, FM_MenuId node)
{
    FM_MenuId id = canonical(node);
    if (id == FM_MENU_NONE) return NULL;
    const char *reference = declared_reference(id);
    if (!reference && provider && provider->name &&
        (!provider->pinnable || provider->pinnable(provider->context, id)))
        reference = provider->name(provider->context, id);
    return named_reference(reference) && FM_MyMenu_resolve(provider, reference) == id ? reference : NULL;
}

/* The body's stock occurrence table as MY MENU references: the name a row
 * keeps across bodies, resolved both ways by the body's stock menu provider
 * (fm_stock_names.h). */
static FM_MenuId stock_resolve(void *context, const char *reference)
{
    (void)context;
    return FM_Menu_stockNamed(reference);
}

static const char *stock_name(void *context, FM_MenuId id)
{
    (void)context;
    return FM_Menu_stockReference(id);
}

static bool stock_pinnable(void *context, FM_MenuId id)
{
    (void)context;
    return FM_Menu_stockPinnable(id);
}

const struct FM_MyMenuIdentity *FM_MyMenu_stockIdentity(void)
{
    static const struct FM_MyMenuIdentity identity = {
        NULL, stock_resolve, stock_name, stock_pinnable,
    };
    return &identity;
}
