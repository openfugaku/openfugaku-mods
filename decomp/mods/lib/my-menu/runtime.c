#include "fm_my_menu_document.h"
#include "internal.h"
#include "fm_my_menu_runtime.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_settings.h"
#include <string.h>

struct decode_workspace {
    struct FM_MyMenu model;
    jsmntok_t tokens[FM_MY_MENU_TOKENS];
};

static FM_NATIVE_SETTINGS_SHARED struct FM_MyMenu live;
static FM_NATIVE_SETTINGS_SHARED unsigned int writing_model;

/* The X70's GCC 4.6 has the older __sync builtins; __atomic and the C11
 * memory-order macros need GCC 4.7. */
static bool try_model_lock(void)
{
    return !__sync_lock_test_and_set(&writing_model, 1);
}

static void unlock_model(void)
{
    __sync_lock_release(&writing_model);
}
static struct FM_MyMenuRows rows;
static const struct FM_MyMenuFrontend *frontend;
static bool rows_current;

static int decode(const char *text, int length, void *scratch)
{
    if (!try_model_lock()) return -16;
    struct decode_workspace *workspace = scratch;
    int result = FM_MyMenu_decode(&workspace->model, workspace->tokens, text, length);
    if (!result) {
        workspace->model.header.revision = live.header.revision + 1u;
        live = workspace->model;
    }
    unlock_model();
    return result;
}

static int encode(struct x70_json_writer *writer)
{
    if (!try_model_lock()) return -16;
    int result = FM_MyMenu_encode(&live, writer);
    unlock_model();
    return result;
}

static const struct FM_NativeSettingsDocument document = {
    .capacity = FM_MY_MENU_DOCUMENT_SIZE,
    .decode_workspace = sizeof(struct decode_workspace),
    .decode = decode,
};

static FM_NATIVE_SETTINGS_SHARED struct x70_settings_file settings = {
    .section = "my_menu",
    .filename = "MYMENU.JSN",
    .encode = encode,
    .named_document = &document,
};

static int registration_status;

static void start(void)
{
    FM_MyMenu_defaults(&live);
    registration_status = x70_settings_register(&settings, 300);
}
FM_ON(FM_BootSettings, start);

void FM_MyMenu_configure(const struct FM_MyMenuFrontend *value)
{
    frontend = value;
    FM_MyMenu_providersChanged();
}

void FM_MyMenu_providersChanged(void)
{
    rows_current = false;
}

int FM_MyMenu_loadStatus(void)
{
    if (registration_status < 0) return registration_status;
    return x70_settings_load_status(&settings);
}

const struct FM_MyMenu *FM_MyMenu_model(void)
{
    return FM_MyMenu_loadStatus() == 1 ? &live : NULL;
}

/* Only the transaction's profile can be edited. A delete shifts the
 * following profiles, and an append occupies an otherwise unused slot. */
static struct {
    struct FM_MyMenuHeader header;
    struct FM_MyMenuProfile profile;
    struct FM_NativeSettingsStamp stamp;
    unsigned int slot;
    bool selected;
} edit;

struct FM_MyMenu *FM_MyMenu_beginProfileEdit(const char *id)
{
    if (!try_model_lock()) return NULL;
    if (FM_MyMenu_loadStatus() != 1 || !FM_NativeSettingsReadStamp(&settings, &edit.stamp)) {
        unlock_model();
        return NULL;
    }
    unsigned int slot = FM_MyMenu_activeIndex(&live);
    if (id) {
        for (slot = 0; slot < live.header.count; ++slot)
            if (!strcmp(id, FM_MyMenu_string(&live, live.profiles[slot].id))) break;
        if (slot == live.header.count) {
            unlock_model();
            return NULL;
        }
    }
    edit.header = live.header;
    edit.profile = live.profiles[slot];
    edit.slot = slot;
    edit.selected = !id;
    live.header.active = slot;
    live.header.shown = 0;
    live.header.edit_slot = slot + 1u;
    return &live;
}

struct FM_MyMenu *FM_MyMenu_beginEdit(void)
{
    return FM_MyMenu_beginProfileEdit(NULL);
}

void FM_MyMenu_cancelEdit(void)
{
    if (!live.header.edit_slot) return;
    struct FM_MyMenuProfile *original = &live.profiles[edit.slot];
    if (live.header.edit_deleted)
        memmove(original + 1, original,
                (edit.header.count - edit.slot - 1) * sizeof(*original));
    *original = edit.profile;
    live.header = edit.header;
    rows_current = false;
    unlock_model();
}

bool FM_MyMenu_commitEdit(void)
{
    if (!live.header.edit_slot) return false;
    if (live.header.revision == edit.header.revision) {
        FM_MyMenu_cancelEdit();
        return true;
    }
    const unsigned int shown = edit.header.shown;
    /* A profile chosen while another one is shown is the new active one. */
    const bool chosen = shown && edit.selected && !live.header.edit_deleted && live.header.active != edit.slot;
    if (shown && !chosen && !(live.header.edit_deleted && edit.slot + 1u == shown))
        live.header.shown = shown - (live.header.edit_deleted && edit.slot + 1u < shown);
    if (edit.slot != edit.header.active && !chosen)
        live.header.active = edit.header.active - (live.header.edit_deleted && edit.slot < edit.header.active);
    if (!FM_MyMenu_documentFits(&live) || !FM_NativeSettingsCheckStamp(&settings, edit.stamp) ||
        !FM_NativeSettingsSaveOn(&settings, edit.stamp.medium)) {
        FM_MyMenu_cancelEdit();
        return false;
    }
    live.header.edit_slot = 0;
    live.header.edit_deleted = false;
    live.header.revision = edit.header.revision + 1u;
    FM_MyMenu_compact(&live);
    rows_current = false;
    unlock_model();
    return true;
}

bool FM_MyMenu_show(int index)
{
    const unsigned int shown = index >= 0 && index < live.header.count ? (unsigned int)index + 1u : 0u;
    if (live.header.shown != shown && try_model_lock()) {
        live.header.shown = shown;
        ++live.header.revision;
        rows_current = false;
        unlock_model();
    }
    return live.header.shown != 0;
}

static enum FM_MyMenuResult finish_edit(enum FM_MyMenuResult result)
{
    if (result != FM_MY_MENU_CHANGED) FM_MyMenu_cancelEdit();
    else if (!FM_MyMenu_commitEdit()) return FM_MY_MENU_INVALID;
    return result;
}

enum FM_MyMenuResult FM_MyMenu_toggleNode(FM_MenuId node)
{
    const char *name = FM_MyMenu_name(frontend ? frontend->identity : NULL, node);
    if (!name || !FM_MyMenu_beginEdit()) return FM_MY_MENU_INVALID;
    return finish_edit(FM_MyMenu_toggle(&live, name));
}

static const struct FM_MyMenuRows *current_rows(void)
{
    if (!FM_MyMenu_model()) {
        rows.count = 0;
        rows_current = false;
    } else if (!rows_current || rows.revision != live.header.revision) {
        FM_MyMenu_buildRows(&rows, &live, frontend ? frontend->identity : NULL);
        rows_current = true;
    }
    return &rows;
}

int FM_MyMenu_pageCount(uint32_t parent)
{
    return FM_MyMenu_rowCount(current_rows(), (uint16_t)parent);
}

uint32_t FM_MyMenu_pageItem(uint32_t parent, int index)
{
    return FM_MyMenu_rowItem(current_rows(), (uint16_t)parent, index);
}

uint32_t FM_MyMenu_pageParent(uint32_t item)
{
    return FM_MyMenu_rowParent(current_rows(), (uint16_t)item);
}

void FM_MyMenu_pageNode(uint32_t item, struct FM_MenuNode *out)
{
    FM_MyMenu_rowNode(current_rows(), (uint16_t)item, out);
}

void FM_MyMenu_profileText(struct FM_Text *out)
{
    const struct FM_MyMenu *model = FM_MyMenu_model();
    if (model) strcpy(out->utf8, FM_MyMenu_string(model, FM_MyMenu_active(model)->name));
}

static void pin_toggle(uint32_t item)
{
    (void)item;
    if (!frontend || !frontend->focused) return;
    FM_MenuId node = frontend->focused(frontend->context);
    enum FM_MyMenuResult result = FM_MyMenu_toggleNode(node);
    if (frontend->pin_result) frontend->pin_result(frontend->context, node, result);
}

static int writable(uint32_t item)
{
    (void)item;
    return FM_MyMenu_loadStatus() == 1;
}

static void next_profile(uint32_t item)
{
    (void)item;
    if (!FM_MyMenu_beginEdit()) return;
    unsigned int next = live.header.active + 1u;
    if (next == live.header.count) next = 0;
    (void)finish_edit(FM_MyMenu_setActive(&live, FM_MyMenu_string(&live, live.profiles[next].id)));
}

static void open_view(enum FM_MyMenuViewRequest request)
{
    if (frontend && frontend->open) frontend->open(frontend->context, request);
}

static void open_editor(uint32_t item)
{
    (void)item;
    open_view(FM_MY_MENU_OPEN_EDITOR);
}

static void open_add_items(uint32_t item)
{
    (void)item;
    open_view(FM_MY_MENU_OPEN_ADD_ITEMS);
}

static void open_settings(uint32_t item)
{
    (void)item;
    open_view(FM_MY_MENU_OPEN_SETTINGS);
}

static void open_profiles(uint32_t item)
{
    (void)item;
    open_view(FM_MY_MENU_OPEN_PROFILES);
}

FM_ACTION(my_menu_pin_toggle, .name = "my_menu.pin_toggle", .label = "PIN / UNPIN",
          .run = pin_toggle, .enabled = writable);
FM_ACTION(my_menu_next_profile, .name = "my_menu.next_profile", .label = "NEXT PROFILE",
          .run = next_profile, .enabled = writable);
FM_ACTION(my_menu_open_profiles, .name = "my_menu.open_profiles", .label = "MY MENU PROFILE",
          .run = open_profiles, .enabled = writable);
FM_ACTION(my_menu_open_editor, .name = "my_menu.open_editor", .label = "EDIT MY MENU",
          .run = open_editor, .enabled = writable);
FM_ACTION(my_menu_open_add_items, .name = "my_menu.open_add_items", .label = "ADD ITEMS",
          .run = open_add_items, .enabled = writable);
FM_ACTION(my_menu_open_settings, .name = "my_menu.open_settings", .label = "MY MENU SETTINGS",
          .run = open_settings, .enabled = writable);

/* Stock lists MY MENU beside the SHOOTING MENU: not in playback, where
 * the SHOOTING MENU is hidden. */
enum FM_MenuStatus FM_MyMenu_pageStatus(void)
{
    const FM_MenuId movie = FM_Menu_placeId(FM_STOCK_MENU_PLACE_MOVIE);
    struct FM_MenuNode node;
    if (FM_Menu_getNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING), &node) != FM_Result_DONE ||
        node.status != FM_MenuStatus_HIDDEN)
        return FM_MenuStatus_ENABLED;
    /* A body whose movie position shows tabs of its own hides the shooting menu there as well. */
    return FM_Menu_getNode(movie, &node) == FM_Result_DONE && node.status == FM_MenuStatus_ENABLED &&
        FM_Menu_getParentId(movie) == FM_Menu_getRootId() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

FM_MENU(my_menu, PAGE("MY MENU", STATUS(FM_MyMenu_pageStatus),
    ENTER(FM_MyMenu_providersChanged),
    COMMAND(my_menu_open_profiles, TEXT(FM_MyMenu_profileText)),
    ROWS(FM_MyMenu_pageCount, FM_MyMenu_pageNode, FM_MyMenu_pageItem, FM_MyMenu_pageParent),
    GROUP(customize, "CUSTOMIZE",
        COMMAND(my_menu_open_editor),
        COMMAND(my_menu_open_add_items),
        COMMAND(my_menu_open_settings))), INTERFACE);
