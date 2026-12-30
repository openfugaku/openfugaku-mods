/* The mod menu tables, written by the build (generate.py). */
#define FM_MENU_TABLE
#include "fm_menu_declarations.h"
#include "fm_mod_menu.h"
#include <string.h>

#ifdef FM_MOD_MENU_REFERENCES
const char *FM_ModMenu_reference(FM_MenuId id)
{
    unsigned int node = FM_Id_number(id);
    /* A node with a handle is a computed row; the table names declared nodes
     * only. An interface tree (MY MENU) has no entries, so its nodes read
     * no reference and cannot pin themselves. */
    if (FM_Id_item(id) || node < FM_ID_MOD_FIRST ||
        node - FM_ID_MOD_FIRST >= FM_modMenuNodeCount)
        return 0;
    return FM_modMenuReferences[node - FM_ID_MOD_FIRST];
}

FM_MenuId FM_ModMenu_named(const char *reference)
{
    unsigned int node;
    if (!reference) return FM_MENU_NONE;
    for (node = 0; node < FM_modMenuNodeCount; ++node)
        if (FM_modMenuReferences[node] && !strcmp(FM_modMenuReferences[node], reference))
            return FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + node), 0);
    return FM_MENU_NONE;
}
#else
/* A build with no interface tree names no declared path. */
const char *FM_ModMenu_reference(FM_MenuId id)
{
    (void)id;
    return 0;
}

FM_MenuId FM_ModMenu_named(const char *reference)
{
    (void)reference;
    return FM_MENU_NONE;
}
#endif
