#ifndef FM_MY_MENU_H
#define FM_MY_MENU_H

#include "fm_menu.h"

#ifndef FM_MY_MENU_PROFILES
#define FM_MY_MENU_PROFILES 8
#endif
#ifndef FM_MY_MENU_ENTRIES
#define FM_MY_MENU_ENTRIES 28
#endif
#define FM_MY_MENU_KEY_SIZE 32
#define FM_MY_MENU_TEXT_SIZE 96
#ifndef FM_MY_MENU_POOL_SIZE
#define FM_MY_MENU_POOL_SIZE (1024 + FM_MY_MENU_PROFILES * (64 + 28 * FM_MY_MENU_ENTRIES))
#endif
#ifndef FM_MY_MENU_DOCUMENT_SIZE
/* Rounded for targets whose SD card buffers are read by DMA. */
#define FM_MY_MENU_DOCUMENT_SIZE \
    ((2048 + FM_MY_MENU_PROFILES * (128 + 56 * FM_MY_MENU_ENTRIES) + 63) & ~63)
#endif
#define FM_MY_MENU_VERSION 2

struct FM_MyMenuEntry {
    uint16_t uid, reference, extra;
};

struct FM_MyMenuProfile {
    uint16_t id, name, icon, count, extra;
    struct FM_MyMenuEntry entries[FM_MY_MENU_ENTRIES];
};

struct FM_MyMenuHeader {
    uint32_t revision;
    uint16_t count, active, next_uid;
    uint16_t root_extra, extra, pool_used, pin_shortcut;
    uint16_t edit_slot, open_to;
    /* One more than the profile shown in place of the active one until the
     * menu opens again, or 0. Not saved. */
    uint16_t shown;
    bool pin_dots, edit_deleted;
};

struct FM_MyMenu {
    struct FM_MyMenuHeader header;
    struct FM_MyMenuProfile profiles[FM_MY_MENU_PROFILES];
    char pool[FM_MY_MENU_POOL_SIZE];
};

/* Text stays valid until the next load, save compaction, or canceled edit. */
static inline const char *FM_MyMenu_string(const struct FM_MyMenu *menu, uint16_t offset)
{
    return menu->pool + offset;
}

enum FM_MyMenuResult {
    FM_MY_MENU_CHANGED,
    FM_MY_MENU_UNCHANGED,
    FM_MY_MENU_INVALID,
    FM_MY_MENU_FULL,
    FM_MY_MENU_LAST_PROFILE,
};

/* Body policy for a new document. Saved shortcuts retain their control name. */
const char *FM_MyMenu_defaultPinShortcut(void);
void FM_MyMenu_defaults(struct FM_MyMenu *);
enum FM_MyMenuResult FM_MyMenu_newProfile(struct FM_MyMenu *, const char *id, const char *name);
enum FM_MyMenuResult FM_MyMenu_renameProfile(struct FM_MyMenu *, const char *name);
enum FM_MyMenuResult FM_MyMenu_deleteProfile(struct FM_MyMenu *);
enum FM_MyMenuResult FM_MyMenu_setActive(struct FM_MyMenu *, const char *id);
enum FM_MyMenuResult FM_MyMenu_setIcon(struct FM_MyMenu *, const char *icon);
enum FM_MyMenuResult FM_MyMenu_setPinShortcut(struct FM_MyMenu *, const char *control);
enum FM_MyMenuResult FM_MyMenu_setPinDots(struct FM_MyMenu *, bool enabled);
/* Where the menu opens: FM_MY_MENU_OPEN_LAST or a body-defined page key. */
#define FM_MY_MENU_OPEN_LAST "last"
enum FM_MyMenuResult FM_MyMenu_setOpenTo(struct FM_MyMenu *, const char *page);
enum FM_MyMenuResult FM_MyMenu_pin(struct FM_MyMenu *, const char *reference);
enum FM_MyMenuResult FM_MyMenu_unpin(struct FM_MyMenu *, const char *reference);
enum FM_MyMenuResult FM_MyMenu_toggle(struct FM_MyMenu *, const char *reference);
enum FM_MyMenuResult FM_MyMenu_addSection(struct FM_MyMenu *, const char *name);
enum FM_MyMenuResult FM_MyMenu_renameSection(struct FM_MyMenu *, uint16_t uid, const char *name);
enum FM_MyMenuResult FM_MyMenu_remove(struct FM_MyMenu *, uint16_t uid);
/* Move to a final index in the stored order, including hidden entries. */
enum FM_MyMenuResult FM_MyMenu_move(struct FM_MyMenu *, uint16_t uid, unsigned int index);
/* The profile on show: the active one, or the one FM_MyMenu_show put in its place. */
unsigned int FM_MyMenu_activeIndex(const struct FM_MyMenu *);
const struct FM_MyMenuProfile *FM_MyMenu_active(const struct FM_MyMenu *);
int FM_MyMenu_entryIndex(const struct FM_MyMenuProfile *, uint16_t uid);
/* The profile's pinned items, and how many it has room for beside its section
 * headings (the first pin adds one). */
unsigned int FM_MyMenu_pinCount(const struct FM_MyMenu *, const struct FM_MyMenuProfile *,
                                unsigned int *capacity);

/* A stock provider names canonical openers, using stock: references. A
 * provider may also name its computed nodes when it has stable keys. */
struct FM_MyMenuIdentity {
    void *context;
    FM_MenuId (*resolve)(void *, const char *);
    const char *(*name)(void *, FM_MenuId);
    bool (*pinnable)(void *, FM_MenuId);
};

/* The identity the body's stock occurrence table answers (fm_stock_names.h),
 * for a frontend that has nothing of its own to name. */
const struct FM_MyMenuIdentity *FM_MyMenu_stockIdentity(void);


FM_MenuId FM_MyMenu_resolve(const struct FM_MyMenuIdentity *, const char *reference);
const char *FM_MyMenu_name(const struct FM_MyMenuIdentity *, FM_MenuId node);

struct FM_MyMenuRows {
    const struct FM_MyMenu *model;
    uint32_t revision;
    uint16_t count;
    struct {
        uint16_t uid, parent;
        FM_MenuId target;
        uint8_t children;
    } rows[FM_MY_MENU_ENTRIES];
};

/* Rebuild at menu open or when providers change. Model revisions trigger a
 * rebuild on the next query by the camera page. Empty sections are omitted. */
void FM_MyMenu_buildRows(struct FM_MyMenuRows *, const struct FM_MyMenu *,
                         const struct FM_MyMenuIdentity *);
int FM_MyMenu_rowCount(const struct FM_MyMenuRows *, uint16_t parent);
uint16_t FM_MyMenu_rowItem(const struct FM_MyMenuRows *, uint16_t parent, int index);
uint16_t FM_MyMenu_rowParent(const struct FM_MyMenuRows *, uint16_t uid);
void FM_MyMenu_rowNode(const struct FM_MyMenuRows *, uint16_t uid, struct FM_MenuNode *);
/* Keep a visible UID. Otherwise pick the row at the former visible index,
 * clamped to the last row. Zero lets the interface select the profile row. */
uint16_t FM_MyMenu_rowFocus(const struct FM_MyMenuRows *, uint16_t uid, int previous_index);

#endif
