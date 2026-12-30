#include "conformance.h"

#define FM_MENU_CONFORMANCE_CAPACITY 256

static int isContainer(enum FM_MenuKind kind)
{
    return kind == FM_MenuKind_PAGE || kind == FM_MenuKind_GROUP;
}

enum FM_MenuConformance FM_Menu_checkRegistered(void)
{
    struct pending {
        FM_MenuId id;
        FM_MenuId parent;
    } stack[FM_MENU_CONFORMANCE_CAPACITY];
    FM_MenuId seen[FM_MENU_CONFORMANCE_CAPACITY];
    int stack_count = 0;
    int seen_count = 0;
    FM_MenuId root = FM_Menu_getRootId();

    if (root == FM_MENU_NONE) return FM_MenuConformance_PROVIDER;
    stack[stack_count].id = root;
    stack[stack_count].parent = FM_MENU_NONE;
    ++stack_count;

    while (stack_count) {
        struct FM_MenuNode node;
        FM_MenuId id;
        FM_MenuId parent;
        int i;

        --stack_count;
        id = stack[stack_count].id;
        parent = stack[stack_count].parent;
        for (i = 0; i < seen_count; ++i)
            if (seen[i] == id) return FM_MenuConformance_ID_SEEN_TWICE;
        if (parent != FM_MENU_NONE &&
            FM_Menu_getParentId(id) != parent)
            return FM_MenuConformance_PARENT_MISMATCH;
        if (seen_count == FM_MENU_CONFORMANCE_CAPACITY)
            return FM_MenuConformance_TOO_LARGE;
        seen[seen_count++] = id;
        if (FM_Menu_getNode(id, &node) != FM_Result_DONE)
            return FM_MenuConformance_PROVIDER;
        if (!isContainer(node.kind)) continue;
        if (node.child_count < 0) return FM_MenuConformance_CHILD_COUNT;
        if (FM_Menu_getChildId(id, node.child_count) != FM_MENU_NONE)
            return FM_MenuConformance_CHILD_COUNT;
        if (node.child_count > FM_MENU_CONFORMANCE_CAPACITY - stack_count)
            return FM_MenuConformance_TOO_LARGE;
        for (i = node.child_count - 1; i >= 0; --i) {
            FM_MenuId child = FM_Menu_getChildId(id, i);
            if (child == FM_MENU_NONE) return FM_MenuConformance_CHILD_COUNT;
            stack[stack_count].id = child;
            stack[stack_count].parent = id;
            ++stack_count;
        }
    }
    return FM_MenuConformance_OK;
}
