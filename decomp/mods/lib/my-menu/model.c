#include "internal.h"
#include <string.h>

static struct FM_MyMenuProfile *active(struct FM_MyMenu *menu)
{
    return &menu->profiles[menu->header.active];
}

unsigned int FM_MyMenu_activeIndex(const struct FM_MyMenu *menu)
{
    return menu->header.shown ? menu->header.shown - 1u : menu->header.active;
}

const struct FM_MyMenuProfile *FM_MyMenu_active(const struct FM_MyMenu *menu)
{
    return &menu->profiles[FM_MyMenu_activeIndex(menu)];
}

static bool text_valid(const char *text, size_t capacity)
{
    if (!text || !*text || strlen(text) >= capacity) return false;
    for (; *text; ++text)
        if ((unsigned char)*text < 32) return false;
    return true;
}

static bool key_valid(const char *key)
{
    if (!text_valid(key, FM_MY_MENU_KEY_SIZE)) return false;
    for (; *key; ++key)
        if (!((*key >= 'a' && *key <= 'z') || (*key >= '0' && *key <= '9') ||
              *key == '_' || *key == '-')) return false;
    return true;
}

static enum FM_MyMenuResult changed(struct FM_MyMenu *menu)
{
    ++menu->header.revision;
    return FM_MY_MENU_CHANGED;
}

_Static_assert(FM_MY_MENU_POOL_SIZE >= 64 && FM_MY_MENU_POOL_SIZE <= UINT16_MAX,
               "pool offsets and defaults must fit");

uint16_t FM_MyMenu_internTail(struct FM_MyMenu *menu, unsigned int end)
{
    uint16_t start = menu->header.pool_used;
    for (uint16_t i = 1; i < start; i += strlen(menu->pool + i) + 1)
        if (!strcmp(menu->pool + i, menu->pool + start)) return i;
    menu->header.pool_used = (uint16_t)end;
    return start;
}

uint16_t FM_MyMenu_intern(struct FM_MyMenu *menu, const char *text)
{
    unsigned int length = strlen(text) + 1;
    unsigned int start = menu->header.pool_used;
    for (unsigned int i = 1; i < start; i += strlen(menu->pool + i) + 1)
        if (!strcmp(menu->pool + i, text)) return (uint16_t)i;
    if (length > sizeof(menu->pool) - start) return 0;
    memmove(menu->pool + start, text, length);
    menu->header.pool_used += length;
    return (uint16_t)start;
}

static bool relocate(uint16_t *offset, uint16_t source, uint16_t target)
{
    if (*offset != source) return false;
    *offset = target;
    return true;
}

void FM_MyMenu_compact(struct FM_MyMenu *menu)
{
    unsigned int target = 1;
    for (unsigned int source = 1; source < menu->header.pool_used;) {
        unsigned int length = strlen(menu->pool + source) + 1;
        bool used = relocate(&menu->header.root_extra, source, target);
        used |= relocate(&menu->header.extra, source, target);
        used |= relocate(&menu->header.pin_shortcut, source, target);
        used |= relocate(&menu->header.open_to, source, target);
        for (unsigned int i = 0; i < menu->header.count; ++i) {
            struct FM_MyMenuProfile *profile = &menu->profiles[i];
            used |= relocate(&profile->id, source, target);
            used |= relocate(&profile->name, source, target);
            used |= relocate(&profile->icon, source, target);
            used |= relocate(&profile->extra, source, target);
            for (unsigned int j = 0; j < profile->count; ++j) {
                used |= relocate(&profile->entries[j].reference, source, target);
                used |= relocate(&profile->entries[j].extra, source, target);
            }
        }
        if (used) {
            memmove(menu->pool + target, menu->pool + source, length);
            target += length;
        }
        source += length;
    }
    menu->header.pool_used = target;
}

static enum FM_MyMenuResult set_text(struct FM_MyMenu *menu, uint16_t *out, const char *text)
{
    if (!strcmp(FM_MyMenu_string(menu, *out), text)) return FM_MY_MENU_UNCHANGED;
    uint16_t offset = FM_MyMenu_intern(menu, text);
    if (!offset) return FM_MY_MENU_FULL;
    *out = offset;
    return changed(menu);
}

static bool active_editable(const struct FM_MyMenu *menu)
{
    return !menu->header.edit_slot ||
           (!menu->header.edit_deleted && menu->header.active + 1u == menu->header.edit_slot);
}

static int profile_index(const struct FM_MyMenu *menu, const char *id)
{
    for (unsigned int i = 0; i < menu->header.count; ++i)
        if (!strcmp(FM_MyMenu_string(menu, menu->profiles[i].id), id)) return (int)i;
    return -1;
}

__attribute__((weak))
const char *FM_MyMenu_defaultPinShortcut(void) { return "af_lock_button"; }

void FM_MyMenu_defaults(struct FM_MyMenu *menu)
{
    memset(menu, 0, sizeof(*menu));
    menu->header.pin_dots = true;
    menu->header.next_uid = 1;
    menu->header.pool_used = 1;
    menu->header.pin_shortcut = FM_MyMenu_intern(menu, FM_MyMenu_defaultPinShortcut());
    menu->header.open_to = FM_MyMenu_intern(menu, FM_MY_MENU_OPEN_LAST);
    FM_MyMenu_newProfile(menu, "default", "MY MENU");
}

enum FM_MyMenuResult FM_MyMenu_newProfile(struct FM_MyMenu *menu, const char *id, const char *name)
{
    if (!key_valid(id) || !text_valid(name, FM_MY_MENU_KEY_SIZE) || profile_index(menu, id) >= 0)
        return FM_MY_MENU_INVALID;
    if (menu->header.count == FM_MY_MENU_PROFILES) return FM_MY_MENU_FULL;
    uint16_t used = menu->header.pool_used;
    uint16_t id_offset = FM_MyMenu_intern(menu, id);
    uint16_t name_offset = FM_MyMenu_intern(menu, name);
    uint16_t icon_offset = FM_MyMenu_intern(menu, "none");
    if (!id_offset || !name_offset || !icon_offset) {
        menu->header.pool_used = used;
        return FM_MY_MENU_FULL;
    }
    struct FM_MyMenuProfile *profile = &menu->profiles[menu->header.count++];
    memset(profile, 0, sizeof(*profile));
    profile->id = id_offset;
    profile->name = name_offset;
    profile->icon = icon_offset;
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_renameProfile(struct FM_MyMenu *menu, const char *name)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (!text_valid(name, FM_MY_MENU_KEY_SIZE)) return FM_MY_MENU_INVALID;
    return set_text(menu, &active(menu)->name, name);
}

enum FM_MyMenuResult FM_MyMenu_setIcon(struct FM_MyMenu *menu, const char *icon)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (!key_valid(icon)) return FM_MY_MENU_INVALID;
    return set_text(menu, &active(menu)->icon, icon);
}

enum FM_MyMenuResult FM_MyMenu_setPinShortcut(struct FM_MyMenu *menu, const char *control)
{
    if (!key_valid(control)) return FM_MY_MENU_INVALID;
    return set_text(menu, &menu->header.pin_shortcut, control);
}

enum FM_MyMenuResult FM_MyMenu_setOpenTo(struct FM_MyMenu *menu, const char *page)
{
    if (!key_valid(page)) return FM_MY_MENU_INVALID;
    return set_text(menu, &menu->header.open_to, page);
}

enum FM_MyMenuResult FM_MyMenu_setPinDots(struct FM_MyMenu *menu, bool enabled)
{
    if (menu->header.pin_dots == enabled) return FM_MY_MENU_UNCHANGED;
    menu->header.pin_dots = enabled;
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_setActive(struct FM_MyMenu *menu, const char *id)
{
    int index = id ? profile_index(menu, id) : -1;
    if (index < 0) return FM_MY_MENU_INVALID;
    if (menu->header.active == index) return FM_MY_MENU_UNCHANGED;
    menu->header.active = (uint16_t)index;
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_deleteProfile(struct FM_MyMenu *menu)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (menu->header.count == 1) return FM_MY_MENU_LAST_PROFILE;
    struct FM_MyMenuProfile *profile = active(menu);
    menu->header.edit_deleted = menu->header.edit_slot != 0;
    --menu->header.count;
    memmove(profile, profile + 1, (menu->header.count - menu->header.active) * sizeof(*profile));
    if (menu->header.active == menu->header.count) --menu->header.active;
    return changed(menu);
}

int FM_MyMenu_entryIndex(const struct FM_MyMenuProfile *profile, uint16_t uid)
{
    for (unsigned int i = 0; i < profile->count; ++i)
        if (profile->entries[i].uid == uid) return (int)i;
    return -1;
}

static bool is_section(const struct FM_MyMenu *menu, const struct FM_MyMenuEntry *entry)
{
    return FM_MyMenu_string(menu, entry->reference)[0] == '#';
}

unsigned int FM_MyMenu_pinCount(const struct FM_MyMenu *menu, const struct FM_MyMenuProfile *profile,
                                unsigned int *capacity)
{
    unsigned int sections = 0;
    for (unsigned int i = 0; i < profile->count; ++i)
        sections += is_section(menu, &profile->entries[i]);
    if (capacity) *capacity = FM_MY_MENU_ENTRIES - (sections ? sections : 1u);
    return profile->count - sections;
}

static uint16_t allocate_uid(struct FM_MyMenu *menu)
{
    for (;;) {
        uint16_t uid = menu->header.next_uid++;
        if (!uid) continue;
        unsigned int i = 0;
        while (i < menu->header.count && FM_MyMenu_entryIndex(&menu->profiles[i], uid) < 0) ++i;
        if (i == menu->header.count) return uid;
    }
}

static void insert(struct FM_MyMenu *menu, unsigned int index, uint16_t reference)
{
    struct FM_MyMenuProfile *profile = active(menu);
    struct FM_MyMenuEntry *entry = &profile->entries[index];
    struct FM_MyMenuEntry added = {.uid = allocate_uid(menu), .reference = reference};
    memmove(entry + 1, entry, (profile->count - index) * sizeof(*entry));
    *entry = added;
    ++profile->count;
}

static bool pin_reference(const char *reference)
{
    if (!text_valid(reference, FM_MY_MENU_TEXT_SIZE)) return false;
    const char *key;
    if (!strncmp(reference, "mod:", 4)) key = reference + 4;
    else if (!strncmp(reference, "stock:", 6)) key = reference + 6;
    else return false;
    return *key != 0;
}

static int reference_index(const struct FM_MyMenu *menu, const struct FM_MyMenuProfile *profile,
                           const char *reference)
{
    for (unsigned int i = 0; i < profile->count; ++i)
        if (!strcmp(FM_MyMenu_string(menu, profile->entries[i].reference), reference)) return (int)i;
    return -1;
}

enum FM_MyMenuResult FM_MyMenu_pin(struct FM_MyMenu *menu, const char *reference)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (!pin_reference(reference)) return FM_MY_MENU_INVALID;
    struct FM_MyMenuProfile *profile = active(menu);
    if (reference_index(menu, profile, reference) >= 0) return FM_MY_MENU_UNCHANGED;

    bool has_section = false;
    for (unsigned int i = 0; i < profile->count; ++i)
        has_section |= is_section(menu, &profile->entries[i]);
    if ((unsigned int)profile->count + (has_section ? 1u : 2u) > FM_MY_MENU_ENTRIES)
        return FM_MY_MENU_FULL;
    uint16_t used = menu->header.pool_used;
    uint16_t offset = FM_MyMenu_intern(menu, reference);
    uint16_t heading = has_section ? 0 : FM_MyMenu_intern(menu, "#PINNED");
    if (!offset || (!has_section && !heading)) {
        menu->header.pool_used = used;
        return FM_MY_MENU_FULL;
    }
    if (heading) insert(menu, profile->count, heading);
    insert(menu, profile->count, offset);
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_unpin(struct FM_MyMenu *menu, const char *reference)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (!pin_reference(reference)) return FM_MY_MENU_INVALID;
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(menu);
    int index = reference_index(menu, profile, reference);
    if (index < 0) return FM_MY_MENU_UNCHANGED;
    enum FM_MyMenuResult result = FM_MyMenu_remove(menu, profile->entries[index].uid);
    /* The heading the first pin added goes with the last item; a renamed one stays. */
    if (profile->count == 1 &&
        !strcmp(FM_MyMenu_string(menu, profile->entries[0].reference), "#PINNED"))
        result = FM_MyMenu_remove(menu, profile->entries[0].uid);
    return result;
}

enum FM_MyMenuResult FM_MyMenu_toggle(struct FM_MyMenu *menu, const char *reference)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    enum FM_MyMenuResult result = FM_MyMenu_unpin(menu, reference);
    return result == FM_MY_MENU_UNCHANGED ? FM_MyMenu_pin(menu, reference) : result;
}

enum FM_MyMenuResult FM_MyMenu_addSection(struct FM_MyMenu *menu, const char *name)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    if (!text_valid(name, FM_MY_MENU_TEXT_SIZE - 1)) return FM_MY_MENU_INVALID;
    if (active(menu)->count == FM_MY_MENU_ENTRIES) return FM_MY_MENU_FULL;
    char heading[FM_MY_MENU_TEXT_SIZE] = "#";
    strcpy(heading + 1, name);
    uint16_t offset = FM_MyMenu_intern(menu, heading);
    if (!offset) return FM_MY_MENU_FULL;
    insert(menu, active(menu)->count, offset);
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_renameSection(struct FM_MyMenu *menu, uint16_t uid, const char *name)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    struct FM_MyMenuProfile *profile = active(menu);
    int index = FM_MyMenu_entryIndex(profile, uid);
    if (index < 0 || FM_MyMenu_string(menu, profile->entries[index].reference)[0] != '#' ||
        !text_valid(name, FM_MY_MENU_TEXT_SIZE - 1)) return FM_MY_MENU_INVALID;
    char heading[FM_MY_MENU_TEXT_SIZE] = "#";
    strcpy(heading + 1, name);
    return set_text(menu, &profile->entries[index].reference, heading);
}

enum FM_MyMenuResult FM_MyMenu_remove(struct FM_MyMenu *menu, uint16_t uid)
{
    struct FM_MyMenuProfile *profile = active(menu);
    int index = FM_MyMenu_entryIndex(profile, uid);
    if (index < 0) return FM_MY_MENU_INVALID;
    struct FM_MyMenuEntry *entry = &profile->entries[index];
    --profile->count;
    memmove(entry, entry + 1, (profile->count - (unsigned int)index) * sizeof(*entry));
    return changed(menu);
}

enum FM_MyMenuResult FM_MyMenu_move(struct FM_MyMenu *menu, uint16_t uid, unsigned int index)
{
    if (!active_editable(menu)) return FM_MY_MENU_INVALID;
    struct FM_MyMenuProfile *profile = active(menu);
    int old = FM_MyMenu_entryIndex(profile, uid);
    if (old < 0 || index >= profile->count) return FM_MY_MENU_INVALID;
    unsigned int from = (unsigned int)old;
    if (from == index) return FM_MY_MENU_UNCHANGED;
    struct FM_MyMenuEntry entry = profile->entries[from];
    if (from < index)
        memmove(&profile->entries[from], &profile->entries[from + 1], (index - from) * sizeof(entry));
    else
        memmove(&profile->entries[index + 1], &profile->entries[index], (from - index) * sizeof(entry));
    profile->entries[index] = entry;
    return changed(menu);
}
