#include "fm_my_menu.h"
#include <string.h>

static int find_row(const struct FM_MyMenuRows *rows, uint16_t uid)
{
    for (unsigned int i = 0; i < rows->count; ++i)
        if (rows->rows[i].uid == uid) return (int)i;
    return -1;
}

void FM_MyMenu_buildRows(struct FM_MyMenuRows *rows, const struct FM_MyMenu *model,
                         const struct FM_MyMenuIdentity *identity)
{
    rows->model = model;
    rows->revision = model->header.revision;
    rows->count = 0;
    uint16_t heading = 0;
    int group = -1;
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(model);
    for (unsigned int i = 0; i < profile->count; ++i) {
        const struct FM_MyMenuEntry *entry = &profile->entries[i];
        if (FM_MyMenu_string(model, entry->reference)[0] == '#') {
            heading = entry->uid;
            group = -1;
            continue;
        }
        FM_MenuId target = FM_MyMenu_resolve(identity, FM_MyMenu_string(model, entry->reference));
        if (target == FM_MENU_NONE) continue;
        if (heading && group < 0) {
            group = rows->count++;
            rows->rows[group].uid = heading;
            rows->rows[group].parent = 0;
            rows->rows[group].children = 0;
            rows->rows[group].target = FM_MENU_NONE;
        }
        if (group >= 0) ++rows->rows[group].children;
        unsigned int next = rows->count++;
        rows->rows[next].uid = entry->uid;
        rows->rows[next].parent = heading;
        rows->rows[next].children = 0;
        rows->rows[next].target = target;
    }
}

int FM_MyMenu_rowCount(const struct FM_MyMenuRows *rows, uint16_t parent)
{
    if (parent) {
        int index = find_row(rows, parent);
        return index < 0 ? 0 : rows->rows[index].children;
    }
    int count = 0;
    for (unsigned int i = 0; i < rows->count; ++i)
        if (!rows->rows[i].parent) ++count;
    return count;
}

uint16_t FM_MyMenu_rowItem(const struct FM_MyMenuRows *rows, uint16_t parent, int index)
{
    for (unsigned int i = 0; index >= 0 && i < rows->count; ++i)
        if (rows->rows[i].parent == parent && index-- == 0) return rows->rows[i].uid;
    return 0;
}

uint16_t FM_MyMenu_rowParent(const struct FM_MyMenuRows *rows, uint16_t uid)
{
    int index = find_row(rows, uid);
    return index < 0 ? 0 : rows->rows[index].parent;
}

void FM_MyMenu_rowNode(const struct FM_MyMenuRows *rows, uint16_t uid, struct FM_MenuNode *out)
{
    int index = find_row(rows, uid);
    if (index < 0) {
        out->status = FM_MenuStatus_HIDDEN;
        return;
    }
    FM_MenuId target = rows->rows[index].target;
    if (target != FM_MENU_NONE) {
        if (FM_Menu_getNode(target, out) != FM_Result_DONE) {
            out->status = FM_MenuStatus_HIDDEN;
            return;
        }
        out->kind = FM_MenuKind_LINK;
        out->target = target;
        out->child_count = 0;
        out->action = FM_ACTION_NONE;
        return;
    }
    out->kind = FM_MenuKind_GROUP;
    out->child_count = rows->rows[index].children;
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(rows->model);
    int entry = FM_MyMenu_entryIndex(profile, uid);
    if (entry < 0) {
        out->status = FM_MenuStatus_HIDDEN;
        return;
    }
    const char *text = FM_MyMenu_string(rows->model, profile->entries[entry].reference) + 1;
    size_t length = strlen(text);
    if (length >= sizeof(out->label.utf8)) {
        length = sizeof(out->label.utf8) - 1;
        while (((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    }
    memcpy(out->label.utf8, text, length);
    out->label.utf8[length] = 0;
}

uint16_t FM_MyMenu_rowFocus(const struct FM_MyMenuRows *rows, uint16_t uid, int previous_index)
{
    int visible = 0;
    uint16_t last = 0, replacement = 0;
    for (unsigned int i = 0; i < rows->count; ++i) {
        if (rows->rows[i].target == FM_MENU_NONE) continue;
        last = rows->rows[i].uid;
        if (last == uid) return uid;
        if (visible++ == previous_index) replacement = last;
    }
    if (previous_index < 0) return 0;
    return replacement ? replacement : last;
}
