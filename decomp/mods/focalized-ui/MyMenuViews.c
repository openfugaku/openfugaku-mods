#include "my_menu_views.h"

#include "BackButton.h"
#include "Confirmation.h"
#include "FullPageTitle.h"
#include "KeyActionRow.h"
#include "MenuStack.h"
#include "OptionList.h"
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
#include "fm_event.h"
#endif
#include "fm_menu_declare.h"
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
#include "fm_menu_events.h"
#endif
#include "fm_text_entry.h"
#include "focal_components.h"
#include "focal_layout_text.h"
#include "focal_lazy_list.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_timer.h"
#include "input_profile.h"
#include "menu_observation.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include <stdarg.h>
#include <string.h>

#ifndef FM_DECLARATIONS_READ
#include "fm_menu_declarations.h"
#endif

/* These captions use only strings and unsigned decimal values. Keep their
 * writes bounded on targets without stdio. */
static void format_text(char *out, size_t capacity, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    char *end = out + capacity - 1;
    while (*format && out < end) {
        if (*format != '%') {
            *out++ = *format++;
            continue;
        }
        char digits[11];
        const char *text;
        if (*++format == 's') {
            text = va_arg(arguments, const char *);
        } else {
            unsigned int value = va_arg(arguments, unsigned int);
            char *digit = digits + sizeof digits - 1;
            *digit = 0;
            do {
                *--digit = '0' + value % 10u;
                value /= 10u;
            } while (value);
            text = digit;
        }
        ++format;
        while (*text && out < end) *out++ = *text++;
    }
    *out = 0;
    va_end(arguments);
}

enum page_kind { EDIT, ADD, SETTINGS, SWITCH_PROFILE, PROFILES, PROFILE, PIN_BUTTON, OPEN_TO };
/* MY MENU SETTINGS rows; OPEN MENU TO only when the body offers targets. */
enum settings_row { SETTING_PROFILES, SETTING_PIN_BUTTON, SETTING_OPEN_TO, SETTING_PIN_DOTS };
enum text_kind { NEW_SECTION, RENAME_SECTION, NEW_PROFILE, RENAME_PROFILE };

#ifndef FM_MY_MENU_ADD_ROWS
#define FM_MY_MENU_ADD_ROWS 128
#endif

struct add_rows {
    FM_MenuId ids[FM_MY_MENU_ADD_ROWS];
    unsigned int count;
};
struct views {
    enum page_kind page;
    uint32_t list;
    struct Focal_FocusRequest focus;
    FM_MenuId add_parent;
    FM_MenuId add_tab;
    FM_MenuId add_path[8];
    unsigned int add_return_row[8];
    unsigned int add_depth;
    struct add_rows add;
    uint16_t grabbed, row_height, heading_height;
    struct FM_MyMenu *edit;
    unsigned char deleting;
};

static const struct Focalized_MyMenuBody *body;

static const struct {
    const char *name;
    unsigned short glyph;
} profile_icons[] = {
    {"none", 0xf2e8}, {"star", 0xf112}, {"portrait", 0xf037},
    {"people", 0xf10e}, {"landscape", 0xf010}, {"nature", 0xf1c6},
    {"street", 0xf02b}, {"travel", 0xf0c4}, {"night", 0xf012},
    {"macro", 0xf019}, {"sport", 0xf011}, {"pet", 0xf01b},
    {"movie", 0xf02c}, {"heart", 0xf038},
};

unsigned int Focalized_myMenuProfileGlyph(const char *name)
{
    for (unsigned int i = 0; i < sizeof profile_icons / sizeof profile_icons[0]; ++i)
        if (!strcmp(profile_icons[i].name, name)) return profile_icons[i].glyph;
    return profile_icons[0].glyph;
}
static FM_MenuId selected = FM_MENU_NONE;
static const char *feedback;
static char pin_feedback[FOCAL_TEXT_BYTES];
static uint32_t feedback_timer;
static uint32_t feedback_until;
static enum text_kind text_operation;
static uint16_t text_uid;
static uint32_t text_revision;
static char profile_id[FM_MY_MENU_KEY_SIZE];
static bool icon_for_new_profile;

static const struct {
    const char *name, *label;
} icons[] = {
    {"none", FM_N("NONE (MY ONLY)")}, {"star", FM_N("STAR")}, {"portrait", FM_N("PORTRAIT")},
    {"people", FM_N("GROUP")}, {"landscape", FM_N("LANDSCAPE")}, {"nature", FM_N("NATURE")},
    {"street", FM_N("STREET")}, {"travel", FM_N("TRAVEL")}, {"night", FM_N("NIGHT")},
    {"macro", FM_N("MACRO")}, {"sport", FM_N("SPORT")}, {"pet", FM_N("PET")},
    {"movie", FM_N("MOVIE")}, {"heart", FM_N("FAVORITE")},
};

static void redraw(void)
{
    Focalized_MenuStack_changed();
    FM_FocalHost_redraw();
}

static void clear_feedback(void *context)
{
    (void)context;
    feedback = NULL;
    redraw();
}

static void notify(const char *text)
{
    feedback = FM_Text_runtime(text);
    feedback_until = Focal_nowMs() + 2000;
    if (feedback_timer) Focal_Timer_start(feedback_timer, Focal_nowMs(), 2000, clear_feedback, NULL);
    redraw();
}

static struct FM_MyMenu *begin(void)
{
    struct FM_MyMenu *menu = FM_MyMenu_beginEdit();
    if (!menu) notify(FM_N("MY MENU IS READ ONLY"));
    return menu;
}

static bool finish(enum FM_MyMenuResult result)
{
    if (result == FM_MY_MENU_CHANGED) {
        if (!FM_MyMenu_commitEdit()) {
            notify(FM_N("COULD NOT SAVE MY MENU"));
            return false;
        }
    } else {
        FM_MyMenu_cancelEdit();
        if (result == FM_MY_MENU_FULL) notify(FM_N("MY MENU IS FULL"));
        if (result == FM_MY_MENU_LAST_PROFILE) notify(FM_N("CANNOT DELETE LAST PROFILE"));
        if (result == FM_MY_MENU_INVALID) notify(FM_N("COULD NOT UPDATE MY MENU"));
    }
    redraw();
    return result == FM_MY_MENU_CHANGED || result == FM_MY_MENU_UNCHANGED;
}

static FM_MenuId page_id(unsigned int number) { return FM_Id_make(number, 0); }

static void open_page(unsigned int number)
{
    Focalized_MenuStack_requestOpen(page_id(number));
}

/* The visible row may be an arrangement link. A shortcut pins the stock or
 * mod row it represents. A row of MY MENU's own list links to the row it
 * pins, so the shortcut there acts on that row and removes the entry. */
static FM_MenuId pin_target(FM_MenuId row)
{
    struct FM_MenuNode node;
    if (row != FM_MENU_NONE && FM_Id_number(row) == FM_MENU_my_menu__rows &&
        FM_Menu_getNode(row, &node) == FM_Result_DONE && node.kind == FM_MenuKind_LINK)
        row = node.target;
    if (row == FM_MENU_NONE || FM_Id_number(row) == FM_MENU_my_menu__rows ||
        !Focalized_resolveNode(row, &node) || node.status == FM_MenuStatus_HIDDEN)
        return FM_MENU_NONE;
    return node.id;
}

static FM_MenuId focused(void *context)
{
    (void)context;
    return pin_target(selected);
}

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* The page a MY MENU command asks for. The command's action publishes its change after it runs, and
 * the stack opens no row named before a publication: the page is asked for once the change is out. */
static unsigned int requested_page;
#endif

static void open_view(void *context, enum FM_MyMenuViewRequest request)
{
    (void)context;
    switch (request) {
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    case FM_MY_MENU_OPEN_EDITOR: requested_page = FM_MENU_focal_my_menu_editor; break;
    case FM_MY_MENU_OPEN_ADD_ITEMS: requested_page = FM_MENU_focal_my_menu_add; break;
    case FM_MY_MENU_OPEN_SETTINGS: requested_page = FM_MENU_focal_my_menu_settings; break;
    case FM_MY_MENU_OPEN_PROFILES: requested_page = FM_MENU_focal_my_menu_switch; break;
#else
    case FM_MY_MENU_OPEN_EDITOR: open_page(FM_MENU_focal_my_menu_editor); break;
    case FM_MY_MENU_OPEN_ADD_ITEMS: open_page(FM_MENU_focal_my_menu_add); break;
    case FM_MY_MENU_OPEN_SETTINGS: open_page(FM_MENU_focal_my_menu_settings); break;
    case FM_MY_MENU_OPEN_PROFILES: open_page(FM_MENU_focal_my_menu_switch); break;
#endif
    }
}
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)

static void open_requested(void)
{
    const unsigned int number = requested_page;
    requested_page = 0;
    if (number) open_page(number);
}
FM_ON(FM_MenuChanged, open_requested);
#endif

static const char *control_label(const char *name);
static void pin_result(void *context, FM_MenuId id, enum FM_MyMenuResult result);

void Focalized_myMenuConfigure(void)
{
    static struct FM_MyMenuFrontend frontend = {
        .focused = focused, .open = open_view, .pin_result = pin_result,
    };
    if (body) return;
    body = Focalized_sessionMyMenuBody();
    frontend.identity = FM_MyMenu_stockIdentity();
    frontend.context = body->show_pin_control_in_feedback ? &frontend : NULL;
    FM_MyMenu_configure(&frontend);
}

void Focalized_myMenuSelected(FM_MenuId row, int rail)
{
    selected = rail ? FM_MENU_NONE : row;
}

FM_MenuId Focalized_myMenuFocused(void)
{
    return selected;
}

static const char *open_target_label(const char *name)
{
    for (unsigned int i = 0; body && i < body->open_target_count; ++i)
        if (!strcmp(body->open_targets[i].name, name)) return body->open_targets[i].label;
    return FM_N("LAST POSITION");
}

int Focalized_myMenuOpenTarget(void)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu || !body) return -1;
    const char *name = FM_MyMenu_string(menu, menu->header.open_to);
    for (unsigned int i = 0; i < body->open_target_count; ++i)
        if (!strcmp(body->open_targets[i].name, name)) return (int)body->open_targets[i].key;
    return -1;
}

static enum settings_row settings_row(unsigned int index)
{
    if (index >= SETTING_OPEN_TO && !body->open_target_count) ++index;
    return (enum settings_row)index;
}

static int reference_pinned(const struct FM_MyMenu *menu, const char *name)
{
    if (!menu || !name) return 0;
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(menu);
    for (unsigned int i = 0; i < profile->count; ++i)
        if (!strcmp(FM_MyMenu_string(menu, profile->entries[i].reference), name)) return 1;
    return 0;
}

static const char *reference(FM_MenuId row)
{
    return body ? FM_MyMenu_name(FM_MyMenu_stockIdentity(), pin_target(row)) : NULL;
}

int Focalized_myMenuPinned(FM_MenuId row)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    return menu && menu->header.pin_dots && FM_MyMenu_active(menu)->count &&
        reference_pinned(menu, reference(row));
}

unsigned int Focalized_myMenuGlyph(unsigned int *profile_glyph)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    const char *name = menu ? FM_MyMenu_string(menu, FM_MyMenu_active(menu)->icon) : "none";
    const unsigned int my = body && body->icon ? body->icon("none") : 0;
    const unsigned int glyph = my ? body->icon(name) : 0;
    *profile_glyph = glyph == my ? 0 : glyph;
    return my;
}

void Focalized_myMenuCycle(void)
{
    struct FM_MyMenu *menu = begin();
    if (!menu) return;
    const unsigned int next = (menu->header.active + 1u) % menu->header.count;
    finish(FM_MyMenu_setActive(menu, FM_MyMenu_string(menu, menu->profiles[next].id)));
}

static void pin_result(void *context, FM_MenuId id, enum FM_MyMenuResult result)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (result == FM_MY_MENU_CHANGED && menu) {
        struct FM_MenuNode row;
        const struct FM_MyMenuProfile *profile = FM_MyMenu_active(menu);
        const char *name = FM_MyMenu_string(menu, profile->name);
        const char *label = Focalized_resolveNode(id, &row) ? row.label.utf8 : "";
        const bool pinned = reference_pinned(menu, reference(id));
        const char *control = context ? control_label(
            FM_MyMenu_string(menu, menu->header.pin_shortcut)) : "";
        format_text(pin_feedback, sizeof pin_feedback, "%s%s%s %s: %s",
                    control, *control ? "  " : "",
                    pinned ? FM_T("PINNED TO") : FM_T("REMOVED FROM"), FM_Text_runtime(name), label);
        notify(pin_feedback);
    }
    else if (result == FM_MY_MENU_FULL) notify(FM_N("MY MENU IS FULL"));
    else if (result == FM_MY_MENU_INVALID)
        notify(menu ? FM_N("COULD NOT SAVE MY MENU") : FM_N("MY MENU IS READ ONLY"));
}

static void toggle(FM_MenuId id)
{
    id = pin_target(id);
    if (!reference(id)) return;
    pin_result(NULL, id, FM_MyMenu_toggleNode(id));
}

int Focalized_myMenuPinKey(unsigned int key)
{
    if (!body || !key || selected == FM_MENU_NONE) return 0;
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu) return 0;
    const char *control = FM_MyMenu_string(menu, menu->header.pin_shortcut);
    for (unsigned int i = 0; i < body->control_count; ++i) {
        const struct Focalized_MyMenuControl *choice = &body->controls[i];
        if (key == choice->key && !strcmp(choice->name, control)) return 1;
    }
    return 0;
}

int Focalized_myMenuKey(void *context, unsigned int key)
{
    (void)context;
    if (!Focalized_myMenuPinKey(key)) return 0;
    if (reference(selected))
        FM_Action_apply(FM_Id_make(FM_ACTION_my_menu_pin_toggle, 0), FM_ACTION_NONE);
    else
        notify(FM_N("THIS ITEM CANNOT BE PINNED"));
    return 1;
}

static int valid_text(const char *text)
{
    while (*text == ' ') ++text;
    return *text != 0;
}

static const struct FM_MyMenuProfile *managed_profile(const struct FM_MyMenu *menu)
{
    for (unsigned int i = 0; i < menu->header.count; ++i)
        if (!strcmp(profile_id, FM_MyMenu_string(menu, menu->profiles[i].id)))
            return &menu->profiles[i];
    return FM_MyMenu_active(menu);
}

static struct FM_MyMenu *begin_profile(void)
{
    struct FM_MyMenu *menu = FM_MyMenu_beginProfileEdit(profile_id);
    if (!menu) notify(FM_N("COULD NOT UPDATE PROFILE"));
    return menu;
}

static void text_done(const char *text)
{
    const struct FM_MyMenu *current = FM_MyMenu_model();
    if (!text || !current || current->header.revision != text_revision) return;
    while (*text == ' ') ++text;
    char name[FM_MY_MENU_KEY_SIZE];
    size_t len = strlen(text);
    while (len && text[len - 1] == ' ') --len;
    memcpy(name, text, len);
    name[len] = 0;
    struct FM_MyMenu *menu = text_operation == RENAME_PROFILE ? begin_profile() : begin();
    if (!menu) return;
    enum FM_MyMenuResult result = FM_MY_MENU_INVALID;
    switch (text_operation) {
    case NEW_SECTION: result = FM_MyMenu_addSection(menu, name); break;
    case RENAME_SECTION: result = FM_MyMenu_renameSection(menu, text_uid, name); break;
    case RENAME_PROFILE: result = FM_MyMenu_renameProfile(menu, name); break;
    case NEW_PROFILE: {
        /* Stable IDs remain independent of displayed names. Use the first
         * free generated ID, including around imported IDs. */
        for (unsigned int candidate = 1; candidate <= FM_MY_MENU_PROFILES + 1; ++candidate) {
            char id[FM_MY_MENU_KEY_SIZE];
            format_text(id, sizeof id, "profile_%u", candidate);
            unsigned int n = 0;
            while (n < menu->header.count &&
                   strcmp(FM_MyMenu_string(menu, menu->profiles[n].id), id)) ++n;
            if (n != menu->header.count) continue;
            result = FM_MyMenu_newProfile(menu, id, name);
            if (result == FM_MY_MENU_CHANGED) {
                FM_MyMenu_setActive(menu, id);
                strcpy(profile_id, id);
            }
            break;
        }
        break;
    }
    }
    if (finish(result) && text_operation == NEW_PROFILE) {
        icon_for_new_profile = true;
        open_page(FM_MENU_focal_my_menu_icon);
    }
}

static void keyboard(enum text_kind operation, uint16_t uid, const char *initial)
{
    static const char *const titles[] = {
        FM_N("NEW SECTION"), FM_N("RENAME SECTION"), FM_N("NEW PROFILE"), FM_N("RENAME PROFILE"),
    };
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu) return;
    text_revision = menu->header.revision;
    text_operation = operation;
    text_uid = uid;
    FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = FM_Text_runtime(titles[operation]), .initial = initial, .maximum = FM_MY_MENU_KEY_SIZE - 1,
        .validate = valid_text, .done = text_done, .charset = FM_TEXT_ENTRY_CHARSET_UPPER_NAME,
    });
}

static void end_grab(struct views *state, int accept)
{
    if (!state->edit) return;
    state->edit = NULL;
    state->grabbed = 0;
    if (accept) finish(FM_MY_MENU_CHANGED);
    else FM_MyMenu_cancelEdit();
    redraw();
}

static void cleanup(void *context)
{
    struct views *state = context;
    if (state->edit) FM_MyMenu_cancelEdit();
}

/* A reference resolves by scanning every declared mod path and asking the body, and the EDIT
 * page's row callbacks ask for every row on every layout: the active profile's resolutions are
 * kept until the menu, the profile, its entries or the revision change, and every page draw
 * starts afresh (a mod can be hidden in between). */
static struct {
    const struct FM_MyMenu *menu;
    const struct FM_MyMenuProfile *profile;
    uint32_t revision;
    uint16_t count, visible;
    struct FM_MyMenuEntry entries[FM_MY_MENU_ENTRIES];
    FM_MenuId ids[FM_MY_MENU_ENTRIES];
    uint8_t rows[FM_MY_MENU_ENTRIES];
} resolved;

static void resolve_profile(const struct FM_MyMenu *menu)
{
    const struct FM_MyMenuProfile *profile = FM_MyMenu_active(menu);
    const unsigned int count = profile->count < FM_MY_MENU_ENTRIES ? profile->count : FM_MY_MENU_ENTRIES;
    if (resolved.menu == menu && resolved.profile == profile &&
        resolved.revision == menu->header.revision && resolved.count == count &&
        !memcmp(resolved.entries, profile->entries, count * sizeof *profile->entries))
        return;
    resolved.menu = menu;
    resolved.profile = profile;
    resolved.revision = menu->header.revision;
    resolved.count = count;
    resolved.visible = 0;
    memcpy(resolved.entries, profile->entries, count * sizeof *profile->entries);
    for (unsigned int i = 0; i < count; ++i) {
        const char *name = FM_MyMenu_string(menu, profile->entries[i].reference);
        const FM_MenuId id = name[0] == '#' ? FM_MENU_NONE : FM_MyMenu_resolve(FM_MyMenu_stockIdentity(), name);
        resolved.ids[i] = id;
        if (name[0] == '#' || id != FM_MENU_NONE) resolved.rows[resolved.visible++] = (uint8_t)i;
    }
}

static unsigned int visible_entry_count(const struct FM_MyMenu *menu, uint32_t index,
                                        const struct FM_MyMenuEntry **entry)
{
    resolve_profile(menu);
    if (entry && index < resolved.visible) *entry = &resolved.profile->entries[resolved.rows[index]];
    return resolved.visible;
}

/* The resolved node of one of the active profile's entries. */
static FM_MenuId entry_id(const struct FM_MyMenu *menu, const struct FM_MyMenuEntry *entry)
{
    resolve_profile(menu);
    const unsigned int i = (unsigned int)(entry - resolved.profile->entries);
    return i < resolved.count ? resolved.ids[i] : FM_MENU_NONE;
}

static int add_available(FM_MenuId id, const struct FM_MenuNode *node, unsigned int depth)
{
    if (reference(id)) return 1;
    if (depth == 8 || (node->kind != FM_MenuKind_PAGE && node->kind != FM_MenuKind_GROUP))
        return 0;
    for (int i = 0; i < node->child_count; ++i) {
        const FM_MenuId child = FM_Menu_getChildId(node->id, i);
        struct FM_MenuNode row;
        if (Focalized_resolveNode(child, &row) && row.status != FM_MenuStatus_HIDDEN &&
            add_available(child, &row, depth + 1)) return 1;
    }
    return 0;
}

/* Snapshot each category when it opens. The list and its cell callbacks
 * read stable IDs while Clay lays out and reveals portions of the page. */
static void add_children(FM_MenuId parent, struct add_rows *rows, unsigned int depth)
{
    struct FM_MenuNode node;
    if (depth == 8 || !Focalized_resolveNode(parent, &node)) return;
    for (int i = 0; i < node.child_count && rows->count < FM_MY_MENU_ADD_ROWS; ++i) {
        FM_MenuId child = FM_Menu_getChildId(node.id, i);
        struct FM_MenuNode row;
        if (!Focalized_resolveNode(child, &row) || row.status == FM_MenuStatus_HIDDEN) continue;
        if (row.kind == FM_MenuKind_GROUP) add_children(child, rows, depth + 1);
        else if (add_available(child, &row, depth))
            rows->ids[rows->count++] = child;
    }
}

static void refresh_add(struct views *state)
{
    const FM_MenuId parent = state->add_parent;
    state->add.count = 0;
    if (parent != FM_MENU_NONE && reference(parent))
        state->add.ids[state->add.count++] = parent;
    add_children(parent == FM_MENU_NONE ? state->add_tab : parent, &state->add, 0);
}

static FM_MenuId add_row(const struct views *state, unsigned int i)
{
    return i < state->add.count ? state->add.ids[i] : FM_MENU_NONE;
}

static unsigned int pinned_children(const struct FM_MyMenu *menu, FM_MenuId parent)
{
    unsigned int count = 0;
    resolve_profile(menu);
    for (unsigned int i = 0; i < resolved.count; ++i) {
        FM_MenuId child = resolved.ids[i];
        for (unsigned int depth = 0; depth < 8 && child != FM_MENU_NONE; ++depth) {
            child = FM_Menu_getParentId(child);
            if (child == parent) {
                ++count;
                break;
            }
        }
    }
    return count;
}

static FM_MenuId add_tab(unsigned int index, struct FM_MenuNode *out)
{
    FM_MenuId root = FM_Menu_getRootId();
    struct FM_MenuNode node;
    if (FM_Menu_getNode(root, &node) != FM_Result_DONE) return FM_MENU_NONE;
    for (int i = 0; i < node.child_count; ++i) {
        FM_MenuId id = FM_Menu_getChildId(root, i);
        if (id == page_id(FM_MENU_my_menu) || !Focalized_resolveNode(id, out) ||
            out->status == FM_MenuStatus_HIDDEN || out->kind != FM_MenuKind_PAGE) continue;
        if (!index--) return id;
    }
    return FM_MENU_NONE;
}

static void show_at(struct views *state, unsigned int index)
{
    state->focus.index = index;
    ++state->focus.serial;
    redraw();
}

static void back(void *context)
{
    struct views *state = context;
    if (state->edit) {
        end_grab(state, 0);
    } else if (state->page == ADD && state->add_parent != FM_MENU_NONE) {
        --state->add_depth;
        state->add_parent = state->add_path[state->add_depth];
        refresh_add(state);
        show_at(state, state->add_return_row[state->add_depth]);
    } else {
        Focalized_MenuStack_requestBack();
    }
}

static void select_row(void *context, uint32_t index)
{
    struct views *state = context;
    const struct FM_MyMenu *model = FM_MyMenu_model();
    if (!model) return;
    const struct FM_MyMenuProfile *profile = managed_profile(model);
    struct FM_MyMenu *menu;
    switch (state->page) {
    case EDIT: {
        if (state->edit) {
            end_grab(state, 1);
            return;
        }
        const struct FM_MyMenuEntry *entry = NULL;
        visible_entry_count(model, index, &entry);
        if (!entry) {
            keyboard(NEW_SECTION, 0, "");
            return;
        }
        state->edit = begin();
        if (state->edit) state->grabbed = entry->uid;
        redraw();
        break;
    }
    case ADD: {
        const FM_MenuId row = add_row(state, index);
        struct FM_MenuNode node;
        if (!Focalized_resolveNode(row, &node)) return;
        if (row != state->add_parent && node.kind == FM_MenuKind_PAGE && node.child_count) {
            if (state->add_depth == sizeof state->add_path / sizeof state->add_path[0]) break;
            state->add_path[state->add_depth] = state->add_parent;
            state->add_return_row[state->add_depth++] = index;
            state->add_parent = row;
            refresh_add(state);
            show_at(state, 0);
        } else toggle(row);
        break;
    }
    case SETTINGS:
        switch (settings_row(index)) {
        case SETTING_PROFILES: open_page(FM_MENU_focal_my_menu_profiles); break;
        case SETTING_PIN_BUTTON: open_page(FM_MENU_focal_my_menu_pin_button); break;
        case SETTING_OPEN_TO: open_page(FM_MENU_focal_my_menu_open_to); break;
        case SETTING_PIN_DOTS:
            if ((menu = begin())) finish(FM_MyMenu_setPinDots(menu, !menu->header.pin_dots));
            break;
        }
        break;
    case SWITCH_PROFILE:
    case PROFILES:
        if (index == model->header.count) keyboard(NEW_PROFILE, 0, "");
        else if (index < model->header.count) {
            const char *id = FM_MyMenu_string(model, model->profiles[index].id);
            if (state->page == PROFILES) {
                strcpy(profile_id, id);
                open_page(FM_MENU_focal_my_menu_profile);
            } else if ((menu = begin()) && finish(FM_MyMenu_setActive(menu, id))) {
                Focalized_MenuStack_requestBack();
            }
        }
        break;
    case PROFILE:
        if (!index) {
            icon_for_new_profile = false;
            open_page(FM_MENU_focal_my_menu_icon);
        } else if (index == 1) keyboard(RENAME_PROFILE, 0, FM_MyMenu_string(model, profile->name));
        else if (model->header.count == 1) notify(FM_N("CANNOT DELETE LAST PROFILE"));
        else {
            state->deleting = 1;
            redraw();
        }
        break;
    case PIN_BUTTON:
        if ((menu = begin())) {
            finish(FM_MyMenu_setPinShortcut(menu, index ? body->controls[index - 1].name : "off"));
            Focalized_MenuStack_requestBack();
        }
        break;
    case OPEN_TO:
        if ((menu = begin())) {
            finish(FM_MyMenu_setOpenTo(menu, index ? body->open_targets[index - 1].name :
                                                     FM_MY_MENU_OPEN_LAST));
            Focalized_MenuStack_requestBack();
        }
        break;
    }
}

static int row_event(void *context, uint16_t layer, const struct Focal_Event *event)
{
    (void)layer;
    struct views *state = context;
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu) return 0;
    if (event->kind == FOCAL_BACK &&
        (state->edit || (state->page == ADD && state->add_parent != FM_MENU_NONE))) {
        back(state);
        return 1;
    }
    const uint32_t focused_index = Focal_LazyList_focused(state->list, 0);
    if (state->page == EDIT) {
        const struct FM_MyMenuEntry *entry = NULL;
        visible_entry_count(menu, focused_index, &entry);
        if (state->edit && (event->kind == FOCAL_MOVE || event->kind == FOCAL_ADJUST)) {
            int step = 0;
            if (event->kind == FOCAL_ADJUST) step = event->amount < 0 ? -1 : 1;
            else if (event->direction == FOCAL_UP) step = -1;
            else if (event->direction == FOCAL_DOWN) step = 1;
            const struct FM_MyMenuEntry *destination = NULL;
            if (step) visible_entry_count(menu, focused_index + step, &destination);
            if (destination) {
                unsigned int index = (unsigned int)FM_MyMenu_entryIndex(
                    FM_MyMenu_active(menu), destination->uid);
                FM_MyMenu_move(state->edit, state->grabbed, index);
                show_at(state, focused_index + step);
            }
            return 1;
        }
        if (!state->edit && entry && event->kind == FOCAL_MOVE && event->direction == FOCAL_RIGHT) {
            const char *label = FM_MyMenu_string(menu, entry->reference);
            if (*label == '#') {
                keyboard(RENAME_SECTION, entry->uid, label + 1);
                return 1;
            }
        }
        if (!state->edit && entry && event->kind == FOCAL_KEY && event->key == FOCALIZED_KEY_DELETE) {
            const uint16_t uid = entry->uid;
            struct FM_MyMenu *edit = begin();
            if (edit) finish(FM_MyMenu_remove(edit, uid));
            return 1;
        }
    }
    if (state->page == ADD && state->add_parent == FM_MENU_NONE && event->kind == FOCAL_MOVE &&
        (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT)) {
        struct FM_MenuNode unused;
        unsigned int count = 0, current = 0;
        FM_MenuId tab;
        while ((tab = add_tab(count, &unused)) != FM_MENU_NONE) {
            if (tab == state->add_tab) current = count;
            ++count;
        }
        if (count) {
            current = (current + (event->direction == FOCAL_LEFT ? count - 1 : 1)) % count;
            state->add_tab = add_tab(current, &unused);
            refresh_add(state);
            show_at(state, 0);
        }
        return 1;
    }
    return 0;
}

static unsigned int page_rows(const struct views *state, const struct FM_MyMenu *menu)
{
    switch (state->page) {
    case EDIT: return visible_entry_count(menu, 0, NULL) + 1;
    case ADD: return state->add.count;
    case SETTINGS: return body->open_target_count ? 4 : 3;
    case SWITCH_PROFILE:
    case PROFILES: return menu->header.count + 1;
    case PROFILE: return 3;
    case PIN_BUTTON: return body->control_count + 1;
    case OPEN_TO: return body->open_target_count + 1;
    }
    return 0;
}

static float row_height(const void *context, uint32_t index)
{
    const struct views *state = context;
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (state->page == EDIT && menu) {
        const struct FM_MyMenuEntry *entry = NULL;
        visible_entry_count(menu, index, &entry);
        if (entry && FM_MyMenu_string(menu, entry->reference)[0] == '#')
            return state->heading_height;
    }
    return state->row_height;
}

static float row_offset(const void *context, uint32_t index)
{
    float offset = 0;
    for (unsigned int i = 0; i < index; ++i) offset += row_height(context, i);
    return offset;
}

static uint32_t row_key(const void *context, uint32_t index)
{
    const struct views *state = context;
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    uint32_t key = index + 1;
    if (state->page == ADD)
        key = Focal_childID(add_row(state, index), state->add_parent);
    if (state->page == EDIT && menu) {
        const struct FM_MyMenuEntry *entry = NULL;
        visible_entry_count(menu, index, &entry);
        key = entry ? entry->uid : UINT16_MAX + 1u;
    }
    const uint32_t revision = menu ? menu->header.revision : 0;
    const unsigned int appearance = (index == Focal_LazyList_focused(state->list, 0)) |
        ((state->grabbed == key && state->grabbed) << 1);
    return Focal_childID(Focal_childID(key, revision), appearance);
}

static void row_focused(void *context, uint32_t index)
{
    (void)index;
    Focal_relayout(context);
}

static const char *control_label(const char *name)
{
    for (unsigned int i = 0; i < body->control_count; ++i)
        if (!strcmp(body->controls[i].name, name)) return body->controls[i].label;
    return FM_N("OFF");
}

static void row_cell(const void *data)
{
    const struct Focal_LazyRow *cell = data;
    const struct views *state = cell->context;
    const struct Focal_Theme *theme = Focal_theme();
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (!menu) return;
    const struct FM_MyMenuProfile *profile = managed_profile(menu);
    const unsigned int index = cell->index;
    const int focused_row = index == Focal_LazyList_focused(state->list, 0);
    const char *label = "", *value = NULL;
    struct Focal_Row native = {0};
    struct FM_MenuNode row;
    char count_text[20];
    int checked = 0, opens = 0, section = 0, grabbed = 0;
    switch (state->page) {
    case EDIT: {
        const struct FM_MyMenuEntry *entry = NULL;
        visible_entry_count(menu, index, &entry);
        if (!entry) {
            label = FM_N("+ ADD SECTION");
            opens = 1;
            break;
        }
        const char *name = FM_MyMenu_string(menu, entry->reference);
        section = name[0] == '#';
        grabbed = entry->uid == state->grabbed;
        if (section) {
            label = name + 1;
            if (focused_row && !grabbed) value = FM_N("RENAME >");
        } else {
            const FM_MenuId id = entry_id(menu, entry);
            if (Focalized_MenuRows_describe(id, &native)) {
                label = native.label.utf8;
                value = native.value.utf8;
                native.opens = 0;
            }
        }
        break;
    }
    case ADD: {
        FM_MenuId id = add_row(state, index);
        if (!Focalized_resolveNode(id, &row)) return;
        const char *name = reference(id);
        const int whole_page = id == state->add_parent;
        label = whole_page ? FM_N("PIN WHOLE PAGE") : row.label.utf8;
        opens = !whole_page && row.kind == FM_MenuKind_PAGE && row.child_count;
        checked = !opens && reference_pinned(menu, name);
        if (whole_page) value = FM_N("SHORTCUT");
        else if (opens) {
            const unsigned int pinned = pinned_children(menu, id);
            if (pinned) {
                format_text(count_text, sizeof count_text, "%u PINNED", pinned);
                value = count_text;
            } else value = FM_N("PAGE");
        } else if (name && !strncmp(name, "mod:", 4)) value = FM_N("MOD");
        break;
    }
    case SETTINGS:
        switch (settings_row(index)) {
        case SETTING_PROFILES:
            label = FM_N("PROFILES");
            format_text(count_text, sizeof count_text, "%u/%u", menu->header.count, FM_MY_MENU_PROFILES);
            value = count_text;
            break;
        case SETTING_PIN_BUTTON:
            label = FM_N("PIN BUTTON");
            value = control_label(FM_MyMenu_string(menu, menu->header.pin_shortcut));
            break;
        case SETTING_OPEN_TO:
            label = FM_N("OPEN MENU TO");
            value = open_target_label(FM_MyMenu_string(menu, menu->header.open_to));
            break;
        case SETTING_PIN_DOTS:
            label = FM_N("SHOW PIN DOTS");
            value = menu->header.pin_dots ? FM_N("ON") : FM_N("OFF");
            break;
        }
        opens = settings_row(index) != SETTING_PIN_DOTS;
        break;
    case SWITCH_PROFILE:
    case PROFILES:
        if (index == menu->header.count) label = FM_N("+ NEW PROFILE...");
        else {
            label = FM_MyMenu_string(menu, menu->profiles[index].name);
            if (index == FM_MyMenu_activeIndex(menu)) value = FM_N("ACTIVE");
            if (body->icon) native.icon_glyph = body->icon(FM_MyMenu_string(menu, menu->profiles[index].icon));
        }
        opens = index == menu->header.count || state->page == PROFILES;
        break;
    case PROFILE:
        if (!index) {
            label = FM_N("ICON");
            const char *key = FM_MyMenu_string(menu, profile->icon);
            if (!strcmp(key, "none")) value = FM_N("NONE");
            else if (body->icon) native.value_glyph = body->icon(key);
        } else if (index == 1) {
            label = FM_N("RENAME");
            value = FM_MyMenu_string(menu, profile->name);
        } else label = FM_N("DELETE PROFILE");
        opens = index < 2;
        break;
    case PIN_BUTTON:
        label = index ? body->controls[index - 1].label : FM_N("OFF");
        checked = !strcmp(FM_MyMenu_string(menu, menu->header.pin_shortcut),
                          index ? body->controls[index - 1].name : "off");
        break;
    case OPEN_TO:
        label = index ? body->open_targets[index - 1].label : FM_N("LAST POSITION");
        checked = !strcmp(FM_MyMenu_string(menu, menu->header.open_to),
                          index ? body->open_targets[index - 1].name : FM_MY_MENU_OPEN_LAST);
        break;
    }
    /* Fixed words and the default profile name are runtime text (FM_N); a
     * section heading is the owner's own text. */
    if (!section) label = FM_Text_runtime(label);
    if (value) value = FM_Text_runtime(value);
    struct Focal_GroupStyle style = theme->grouped_menu.group;
    style.margin = 0;
    style.group_gap = 0;
    style.row_height = (unsigned short)cell->height;
    style.focus = grabbed ? (Clay_Color){58, 43, 16, 255} : theme->focus_bar;
    if (section) {
        const Clay_Color ink = grabbed ? theme->accent_my_menu : theme->grouped_menu.heading;
        CLAY(FOCAL_ID("section"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style.row_height)},
                .padding = {.left = style.section_padding_left, .right = style.padding_right},
                .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = focused_row ? style.focus : style.page,
            .border = {.color = theme->accent_my_menu,
                .width = {.left = focused_row ? theme->focus_stripe_width : 0}},
        }) {
            CLAY_TEXT(Focal_text(label, strlen(label)), CLAY_TEXT_CONFIG({
                .fontSize = style.section_size, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            if (value) {
                CLAY(FOCAL_ID("section-spacer"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
                }) {}
                CLAY_TEXT(Focal_text(value, strlen(value)), CLAY_TEXT_CONFIG({
                    .fontSize = style.section_size, .textColor = theme->accent_my_menu,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
        return;
    }
    char glyph[5];
    if (state->page == EDIT && native.value_glyph) {
        glyph[x70_utf8_encode(glyph, native.value_glyph)] = 0;
        value = glyph;
    }
    const int native_icons = state->page == PROFILES || state->page == SWITCH_PROFILE ||
        state->page == PROFILE;
    if (native_icons) {
        Focal_textSet(&native.label, label);
        if (value) Focal_textSet(&native.value, value);
    }
    const unsigned int up = grabbed && index ? X70_ICON_TURNED(X70_ICON_POINTER, 1u) : 0;
    const unsigned int down = grabbed && index + 1 < visible_entry_count(menu, 0, NULL) ?
        X70_ICON_TURNED(X70_ICON_POINTER, 3u) : 0;
    FOCAL_GROUP("card", .style = &style, .fragment = 1) {
        FOCAL_GROUP_ROW("row", .style = &style, .label = label, .value = value,
            .menu_row = native_icons ? &native : NULL, .disabled = native.disabled,
            .opens = opens, .focused = focused_row, .checked = checked,
            .icons = {up, down}, .accent = FOCAL_ACCENT_MY_MENU, .disclosure = theme->disclosure);
    }
}

static void delete_answer(void *context, int accepted, int dismissed)
{
    struct views *state = context;
    state->deleting = 0;
    if (accepted && !dismissed) {
        struct FM_MyMenu *menu = begin_profile();
        if (menu && finish(FM_MyMenu_deleteProfile(menu)))
            Focalized_MenuStack_requestBack();
    }
    redraw();
}

static void category_bar(const struct views *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct FM_MenuNode node;
    CLAY(FOCAL_ID("categories"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->guide_height)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
        .backgroundColor = theme->rail,
        .border = {.color = theme->separator, .width = {.bottom = 1}},
    }) {
        for (unsigned int i = 0;; ++i) {
            FM_MenuId tab = add_tab(i, &node);
            if (tab == FM_MENU_NONE) break;
            unsigned int glyph = 0;
            const char *label = body->category ? body->category(tab, &glyph) : NULL;
            if (!label) label = node.label.utf8;
            const int active = tab == state->add_tab;
            CLAY(FOCAL_IDI("category", i), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .childGap = theme->group.line_gap,
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = active ? (Clay_Color){56, 42, 16, 255} : theme->rail,
                .border = {.color = theme->accent_my_menu, .width = {.bottom = active ? 3 : 0}},
            }) {
                char *encoded = glyph ? Focal_layoutText(5) : NULL;
                if (encoded) {
                    const unsigned int size = x70_utf8_encode(encoded, glyph);
                    CLAY_TEXT(((Clay_String){.chars = encoded, .length = size}),
                        CLAY_TEXT_CONFIG({.fontSize = theme->key_action.key_size,
                            .textColor = active ? theme->accent_my_menu : theme->tab_ink}));
                }
                CLAY_TEXT(Focal_text(label, strlen(label)),
                    CLAY_TEXT_CONFIG({.fontSize = theme->key_action.text_size,
                        .textColor = active ? theme->text : theme->tab_ink,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

static void category_crumb(const struct views *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct FM_MenuNode tab, page;
    if (!Focalized_resolveNode(state->add_tab, &tab) ||
        !Focalized_resolveNode(state->add_parent, &page)) return;
    unsigned int unused = 0;
    const char *category = body->category ? body->category(state->add_tab, &unused) : NULL;
    char crumb[FOCAL_TEXT_BYTES];
    format_text(crumb, sizeof crumb, "<%s / %s", category ? category : tab.label.utf8, page.label.utf8);
    CLAY(FOCAL_ID("tab-crumb"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->guide_height)},
            .padding = {.left = theme->group.padding_left, .right = theme->group.padding_right},
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = (Clay_Color){42, 32, 14, 255},
        .border = {.color = theme->accent_my_menu, .width = {.bottom = 2}},
    }) {
        CLAY_TEXT(Focal_text(crumb, strlen(crumb)), CLAY_TEXT_CONFIG({
            .fontSize = theme->key_action.text_size, .textColor = theme->text,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static const char *visible_feedback(void)
{
    return feedback && (int32_t)(feedback_until - (uint32_t)Focal_nowMs()) > 0 ? feedback : NULL;
}

static void add_title(const struct Focal_Row *title, unsigned int count, unsigned int capacity)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_KeyActionStyle *style = &theme->key_action;
    char counter[24];
    format_text(counter, sizeof counter, "%u/%u", count, capacity);
    CLAY(FOCAL_ID("title-row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                   .padding = {.right = theme->group.padding_right},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->title_background,
        .border = {.color = theme->separator, .width = {.bottom = 1}},
    }) {
        CLAY(FOCAL_ID("title-band"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = title, .appearance = FOCAL_TITLE_APPEARANCE_PAGE_BAND);
        }
        CLAY(FOCAL_ID("slot-counter"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(style->key_size)},
                       .padding = {style->left / 2, style->left / 2, 0, 0},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = count >= capacity ?
                (Clay_Color){128, 36, 36, 255} : (Clay_Color){60, 44, 14, 255},
            .cornerRadius = CLAY_CORNER_RADIUS(theme->group.corner_radius),
            .border = {.color = theme->accent_my_menu, .width = CLAY_BORDER_ALL(1)},
        }) {
            CLAY_TEXT(Focal_text(counter, strlen(counter)),
                CLAY_TEXT_CONFIG({.fontSize = style->text_size, .textColor = theme->text}));
        }
    }
}

void Focalized_myMenuTitle(struct FM_Text *title)
{
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    if (FM_MyMenu_loadStatus() < 0)
        format_text(title->utf8, sizeof title->utf8, "%s", FM_T("MY MENU IS READ ONLY"));
    if (!menu) return;
    const char *name = FM_MyMenu_string(menu, FM_MyMenu_active(menu)->name);
    if (strcmp(name, "MY MENU"))
        format_text(title->utf8, sizeof title->utf8, "%s · %s", FM_T("MY MENU"), name);
}

void Focalized_myMenuRow(FM_MenuId id, struct Focal_Row *row)
{
    switch (FM_Id_number(id)) {
    case FM_MENU_my_menu__rows:
        row->opens = 1;
        return;
    case FM_MENU_my_menu__my_menu_open_profiles:
    case FM_MENU_my_menu__customize__my_menu_open_editor:
    case FM_MENU_my_menu__customize__my_menu_open_add_items:
    case FM_MENU_my_menu__customize__my_menu_open_settings:
        row->opens = 1;
        break;
    default:
        return;
    }
    const struct FM_MyMenu *menu = FM_MyMenu_model();
    unsigned int count, capacity;
    if (!menu) return;
    switch (FM_Id_number(id)) {
    case FM_MENU_my_menu__customize__my_menu_open_editor:
        Focal_textSet(&row->value, FM_T("REORDER"));
        break;
    case FM_MENU_my_menu__customize__my_menu_open_add_items:
        count = FM_MyMenu_pinCount(menu, FM_MyMenu_active(menu), &capacity);
        format_text(row->value.utf8, sizeof row->value.utf8, "%u/%u", count, capacity);
        break;
    default:
        break;
    }
}

int Focalized_myMenuFeedback(void)
{
    const Clay_ElementId timer = FOCAL_ID("feedback-timer");
    Focal_Timer(timer);
    feedback_timer = timer.id;
    const char *message = visible_feedback();
    if (!message) return 0;
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("my-menu-feedback"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                   .padding = {.left = theme->group.padding_left, .right = theme->group.padding_right},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->title_background,
        .border = {.color = theme->accent_my_menu, .width = {.bottom = 1}},
    }) {
        CLAY_TEXT(Focal_text(message, strlen(message)),
                  CLAY_TEXT_CONFIG({.fontSize = theme->key_action.text_size,
                                   .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
    return 1;
}

static void draw_page(const struct FM_MenuView *view, enum page_kind kind)
{
    FOCAL_COMPONENT(Focalized_myMenuPage) {
        struct views *state = FOCAL_STATE(struct views);
        const struct Focal_Theme *theme = Focal_theme();
        const struct FM_MyMenu *menu = FM_MyMenu_model();
        if (!state || !menu || !body) return;
        resolved.menu = NULL;
        const struct FM_MyMenuProfile *profile = kind == PROFILE ?
            managed_profile(menu) : FM_MyMenu_active(menu);
        state->page = kind;
        state->row_height = theme->grouped_menu.group.row_height;
        state->heading_height = theme->grouped_menu.heading_height;
        if (!state->focus.serial) {
            struct FM_MenuNode node;
            state->focus.serial = 1;
            state->add_parent = FM_MENU_NONE;
            if (kind == ADD) {
                state->add_tab = add_tab(0, &node);
                refresh_add(state);
            }
            if (kind == PROFILES || kind == SWITCH_PROFILE) state->focus.index = FM_MyMenu_activeIndex(menu);
            /* A choice list opens on the current choice. */
            if (kind == PIN_BUTTON || kind == OPEN_TO) {
                const unsigned int choices = kind == PIN_BUTTON ? body->control_count : body->open_target_count;
                const char *current = FM_MyMenu_string(menu, kind == PIN_BUTTON ?
                    menu->header.pin_shortcut : menu->header.open_to);
                for (unsigned int i = 0; current && i < choices; ++i)
                    if (!strcmp(current, kind == PIN_BUTTON ? body->controls[i].name :
                                body->open_targets[i].name))
                        state->focus.index = i + 1;
            }

        }
        Focal_onCleanup(state, cleanup);
        struct Focal_Row title = {0};
        const char *profile_name = FM_Text_runtime(FM_MyMenu_string(menu, profile->name));
        /* Feedback (pin results, a refused pin, a full menu) replaces the
         * title for its two seconds on every MY MENU page, as on the tab pages. */
        const char *message = visible_feedback();
        if (message) Focal_textSet(&title.label, message);
        else if (kind == EDIT)
            format_text(title.label.utf8, sizeof title.label.utf8, "%s · %s (%u/%u)",
                     FM_T("EDIT MY MENU"), profile_name, profile->count, FM_MY_MENU_ENTRIES);
        else if (kind == ADD)
            format_text(title.label.utf8, sizeof title.label.utf8, "%s · %s", FM_T("ADD ITEMS"), profile_name);
        else if (kind == PROFILE)
            format_text(title.label.utf8, sizeof title.label.utf8, "%s · %s", FM_T("EDIT PROFILE"), profile_name);
        else Focal_textSet(&title.label, FM_MenuNode_title(view->node));
        const struct Focal_ScrollViewStyle scroll = {
            .indicator_width = theme->scrollbar_width,
            .indicator_inset = theme->scrollbar_inset,
            .indicator_min_length = theme->scrollbar_min_length,
            .indicator_color = theme->scrollbar_color,
            .indicator_persistent = 1,
        };
        const unsigned int count = page_rows(state, menu);
        const uint32_t focus = Focal_LazyList_focused(state->list, 0);
        Focalized_MenuObservation_beginRows(view->id, 0, state->list);
        for (unsigned int i = 0; i < count; ++i)
            Focalized_MenuObservation_row(kind == ADD ? add_row(state, i) : i + 1, 0);
        FM_MenuId observed = kind == ADD ? add_row(state, focus) : focus + 1;
        Focalized_MenuObservation_endRows(focus < count ? observed : FM_MENU_NONE,
                                         focus < count ? (int)focus : -1);
        Focalized_MenuObservation_title(title.label.utf8);
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->group.page,
        }) {
            if (kind == ADD) {
                unsigned int capacity;
                const unsigned int pins = FM_MyMenu_pinCount(menu, profile, &capacity);
                add_title(&title, pins, capacity);
            } else FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_PAGE_BAND);
            FOCAL_BACK_BUTTON(.on_back = back, .context = state);
            if (kind == ADD) {
                if (state->add_parent == FM_MENU_NONE) category_bar(state);
                else category_crumb(state);
            }
            /* A category has its own viewport. Returning from a child
             * uses the explicit focus request, which reveals the opener. */
            FOCAL_KEYED(kind != ADD ? 0u : state->add_parent == FM_MENU_NONE ?
                        state->add_tab : state->add_parent)
            FOCAL_SCROLL_VIEW(FOCAL_ID("scroll"), &scroll,
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                const Clay_ElementId list = FOCAL_ID("rows");
                state->list = list.id;
                Focal_LazyList(list, &(struct Focal_LazyListProps){
                    .count = count, .row_length = row_height,
                    .row_offset = row_offset, .row_key = row_key, .row = row_cell,
                    .on_select = select_row, .on_focus = row_focused,
                    .event_first = row_event, .context = state,
                    .row_reveal = 1, .wraps = 1, .focus = state->focus,
                });
            }
            if (kind == EDIT || kind == ADD) {
                const char *accept = FM_Text_runtime(state->grabbed ? FM_N("DROP") :
                    kind == ADD ? FM_N("ADD/REMOVE") : focus + 1 == count ? FM_N("NEW SECTION") : FM_N("MOVE"));
                struct Focal_FooterHint hints[3] = {
                    {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = accept},
                };
                unsigned int hint_count = 1;
                if (kind == ADD && state->add_parent == FM_MENU_NONE)
                    hints[hint_count++] = (struct Focal_FooterHint){
                        .glyph_role = FOCAL_FOOTER_GLYPH_LEFT, .text = FM_T("TAB")};
                hints[hint_count++] = (struct Focal_FooterHint){
                    .glyph_role = FOCAL_FOOTER_GLYPH_CANCEL,
                    .text = state->grabbed ? FM_T("CANCEL") : FM_T("EXIT")};
                FOCAL_KEY_ACTION_ROW(.id = FOCAL_ID("hints").id, .hints = hints,
                                     .count = hint_count, .placement = FOCAL_KEY_ACTION_FOOTER);
            }
            if (kind == PROFILE) {
                struct Focal_Confirmation dialog = {.line_count = 2};
                Focal_textSet(&dialog.title.label, FM_T("DELETE PROFILE"));
                format_text(dialog.lines[0].utf8, sizeof dialog.lines[0].utf8,
                         "DELETE PROFILE %s?", profile_name);
                unsigned int pinned = 0;
                for (unsigned int i = 0; i < profile->count; ++i)
                    pinned += FM_MyMenu_string(menu, profile->entries[i].reference)[0] != '#';
                format_text(dialog.lines[1].utf8, sizeof dialog.lines[1].utf8,
                         "ITS %u PINNED ITEMS WILL BE REMOVED.", pinned);
                Focal_textSet(&dialog.accept, FM_T("DELETE"));
                Focal_textSet(&dialog.cancel, FM_T("CANCEL"));
                static const struct Focal_ConfirmationDelegate delegate = {.answered = delete_answer};
                FOCAL_CONFIRMATION(.id = FOCAL_ID("delete").id, .dialog = &dialog,
                    .delegate = &delegate, .context = state, .presented = state->deleting,
                    .attach_to_root = 1, .wide = 1, .accent = FOCAL_ACCENT_MY_MENU,
                    .alert_color = (Clay_Color){128, 27, 25, 255}, .alert_ink = theme->text,
                    .content = {.background = theme->title_background, .text = theme->text},
                    .focus = {.index = 1, .serial = 1});
            }
        }
    }
}

void MyMenuEditor(const struct FM_MenuView *view) { draw_page(view, EDIT); }
void MyMenuAdd(const struct FM_MenuView *view) { draw_page(view, ADD); }
void MyMenuSettings(const struct FM_MenuView *view) { draw_page(view, SETTINGS); }
void MyMenuSwitchProfile(const struct FM_MenuView *view) { draw_page(view, SWITCH_PROFILE); }
void MyMenuProfiles(const struct FM_MenuView *view) { draw_page(view, PROFILES); }
void MyMenuProfile(const struct FM_MenuView *view) { draw_page(view, PROFILE); }
static int read_icon(const void *context, unsigned int index, struct Focal_Row *out)
{
    (void)context;
    if (index >= sizeof icons / sizeof icons[0]) return 0;
    *out = (struct Focal_Row){0};
    Focal_textSet(&out->label, FM_Text_runtime(icons[index].label));
    if (body && body->icon) out->icon_glyph = body->icon(icons[index].name);
    return 1;
}

static void icon_dismiss(void *context)
{
    const struct MenuOverlay *overlay = context;
    overlay->dismiss(overlay->context);
}

static void icon_dismissed(void *context)
{
    const struct MenuOverlay *overlay = context;
    overlay->dismissed(overlay->context);
}

static void icon_select(void *context, unsigned int index)
{
    struct FM_MyMenu *menu = begin_profile();
    if (menu && finish(FM_MyMenu_setIcon(menu, icons[index].name))) icon_dismiss(context);
}

void MyMenuIcon(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MyMenuIcon) {
        const struct MenuOverlay *presentation = Focalized_MenuStack_overlay();
        struct MenuOverlay *overlay = FOCAL_STATE(struct MenuOverlay);
        const struct FM_MyMenu *menu = FM_MyMenu_model();
        if (!presentation || !overlay || !menu) return;
        *overlay = *presentation;
        const struct FM_MyMenuProfile *profile = managed_profile(menu);
        const char *name = FM_MyMenu_string(menu, profile->icon);
        unsigned int current = 0;
        for (unsigned int i = 0; i < sizeof icons / sizeof icons[0]; ++i)
            if (!strcmp(icons[i].name, name)) current = i;
        struct Focal_Row title = {0};
        if (icon_for_new_profile)
            format_text(title.label.utf8, sizeof title.label.utf8, "ICON FOR %s",
                     FM_MyMenu_string(menu, profile->name));
        else Focal_textSet(&title.label, FM_MenuNode_title(view->node));
        static const struct Focal_OptionListSource source = {.row = read_icon};
        static const struct Focal_OptionListDelegate delegate = {
            .chosen = icon_select, .dismissed = icon_dismiss, .moved_out = icon_dismissed,
        };
        FOCAL_OPTION_LIST(.id = FOCAL_ID("profile-icon").id,
            .title = &title, .description = "Shown on the MY rail.",
            .source = &source, .delegate = &delegate, .context = overlay,
            .count = sizeof icons / sizeof icons[0], .current = (int)current,
            .focus = {.index = current, .serial = 1},
            .underneath = overlay->underneath, .presented = overlay->presented,
            .accent = FOCAL_ACCENT_MY_MENU);
    }
}
void MyMenuPinButton(const struct FM_MenuView *view) { draw_page(view, PIN_BUTTON); }
void MyMenuOpenTo(const struct FM_MenuView *view) { draw_page(view, OPEN_TO); }

FM_MENU_VIEW(MyMenuEditor);
FM_MENU_VIEW(MyMenuAdd);
FM_MENU_VIEW(MyMenuSettings);
FM_MENU_VIEW(MyMenuSwitchProfile);
FM_MENU_VIEW(MyMenuProfiles);
FM_MENU_VIEW(MyMenuProfile);
FM_MENU_VIEW(MyMenuIcon);
FM_MENU_VIEW(MyMenuPinButton);
FM_MENU_VIEW(MyMenuOpenTo);

FM_MENU(focal_my_menu_editor, PAGE("EDIT MY MENU", DETAIL_VIEW(MyMenuEditor)), INTERFACE);
FM_MENU(focal_my_menu_add, PAGE("ADD ITEMS", DETAIL_VIEW(MyMenuAdd)), INTERFACE);
FM_MENU(focal_my_menu_settings, PAGE("MY MENU SETTINGS", DETAIL_VIEW(MyMenuSettings)), INTERFACE);
FM_MENU(focal_my_menu_switch, PAGE("MY MENU PROFILE", DETAIL_VIEW(MyMenuSwitchProfile)), INTERFACE);
FM_MENU(focal_my_menu_profiles, PAGE("MY MENU PROFILES", DETAIL_VIEW(MyMenuProfiles)), INTERFACE);
FM_MENU(focal_my_menu_profile, PAGE("EDIT PROFILE", DETAIL_VIEW(MyMenuProfile)), INTERFACE);
FM_MENU(focal_my_menu_icon, PAGE("PROFILE ICON", DETAIL_VIEW(MyMenuIcon)), INTERFACE);
FM_MENU(focal_my_menu_pin_button, PAGE("PIN BUTTON", DETAIL_VIEW(MyMenuPinButton)), INTERFACE);
FM_MENU(focal_my_menu_open_to, PAGE("OPEN MENU TO", DETAIL_VIEW(MyMenuOpenTo)), INTERFACE);
