/* Focalized display order over X-T20 2.11 native row keys. Each entry
 * keeps its native table and row so its value and activation still come
 * from the original setting. */
#include "x70mod.h"
#include "menu_arrangement.h"
#include "x70_menu.h"
#include "xpp_settings.h"
#include "x70_lifetime.h"
#include <string.h>
#include "../../lib/settings/generated/ui.h"

extern unsigned int FM_XppFocal_menuOwnRowCount(unsigned int tab);
extern unsigned int FM_XppFocal_menuRowKey(unsigned int tab, unsigned int row);
extern void FM_XppFocal_menuApplyGrouping(void) __attribute__((weak));

static settings_ui_t preferences = {.plugin = "list", .grouped_shooting_menu = true};
static volatile int grouped_menu_setting = 1;
static char settings_buffer[96];

static int read_settings(const char *text, int length)
{
    settings_ui_t value;
    if (json_parse_settings_ui_with_len(text, (size_t)length, &value)) return -22;
    preferences = value;
    grouped_menu_setting = preferences.grouped_shooting_menu ? 1 : 0;
    return 1;
}

static int write_settings(struct x70_json_writer *writer)
{
    preferences.grouped_shooting_menu = grouped_menu_setting != 0;
    return json_emit_settings_ui(&preferences, 0, writer);
}

X70_SHARED struct x70_settings_file FM_XppFocal_uiSettings =
    X70_SETTINGS_SECTION("ui", read_settings, write_settings, settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(FM_XppFocal_uiSettings);

#ifdef XPP_FOCAL_SHOOTING_SECTIONS
static const struct x70_setting_choice grouped_menu_choices[] = {
    {"off", 0}, {"on", 1}, {0, 0},
};
static const char *const grouped_menu_labels[] = {"OFF", "ON"};

static void grouped_menu_changed(int value)
{
    (void)value;
    if (FM_XppFocal_menuApplyGrouping) FM_XppFocal_menuApplyGrouping();
}

X70_MENU_ITEM(grouped_menu_item, VALUE) = {
    .parent = &xpp_menu_screen_node, .key = 0x115, .label = "GROUPED MENU",
    .file = &FM_XppFocal_uiSettings, .value = &grouped_menu_setting,
    .choices = grouped_menu_choices, .choice_labels = grouped_menu_labels,
    .changed = grouped_menu_changed,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#endif

int FM_XppFocal_groupedShootingRequested(void)
{
#ifdef XPP_FOCAL_SHOOTING_SECTIONS
    return grouped_menu_setting != 0;
#else
    return 0;
#endif
}

struct xpp_focal_menu_section {
    const char *title;
    unsigned char tab;
    unsigned char remaining;
    uint16_t keys[12];
};

/* The table and key pairs are from the native REC lists 46 through 50.
 * A native list's remaining rows keep their original relative order. */
static const struct xpp_focal_menu_section sections[] = {
#ifdef XPP_FOCAL_SHOOTING_SECTIONS
    XPP_FOCAL_SHOOTING_SECTIONS
#endif
};

static struct FM_XppFocalShootingRow *rows;
static unsigned int count;

void FM_XppFocal_releaseShooting(void)
{
    x70_free(rows);
    rows = 0;
    count = 0;
}

static void append(unsigned int tab, unsigned int row, unsigned int section, unsigned char *used)
{
    if (used[row]) return;
    used[row] = 1;
    rows[count++] = (struct FM_XppFocalShootingRow){tab, row, section, tab};
}

unsigned int FM_XppFocal_arrangeShooting(void)
{
    /* A byte per native row: the menu lists this scans can hold every declared row
     * (XPP_MY_MENU_ADD_MAX_ROWS), past the 64 bits a word-sized mask held. Allocated,
     * not a task-stack array. */
    unsigned char *used;
    unsigned int native_rows[XPP_FOCAL_SHOOTING_TABS];
    unsigned int capacity = 0;
    FM_XppFocal_releaseShooting();
    for (unsigned int tab = 0; tab < XPP_FOCAL_SHOOTING_TABS; ++tab) {
        native_rows[tab] = FM_XppFocal_menuOwnRowCount(tab);
        capacity += native_rows[tab];
    }
    if (!capacity) return 0;
    rows = x70_malloc(capacity * sizeof *rows);
    used = x70_malloc(XPP_FOCAL_SHOOTING_TABS * XPP_FOCAL_MENU_MAX_ROWS);
    if (!rows || !used) {
        FM_XppFocal_releaseShooting();
        x70_free(used);
        return 0;
    }
    memset(used, 0, XPP_FOCAL_SHOOTING_TABS * XPP_FOCAL_MENU_MAX_ROWS);
    for (unsigned int i = 0; i < sizeof sections / sizeof sections[0]; ++i) {
        const struct xpp_focal_menu_section *section = &sections[i];
        const unsigned int native_count = native_rows[section->tab];
        unsigned char *tab_used = used + section->tab * XPP_FOCAL_MENU_MAX_ROWS;
        for (unsigned int at = 0; at < sizeof section->keys / sizeof section->keys[0] &&
             section->keys[at] != FM_XPP_FOCAL_SECTION_KEYS_END; ++at) {
            const unsigned int key = section->keys[at];
            for (unsigned int row = 0; row < native_count; ++row) {
                if (FM_XppFocal_menuRowKey(section->tab, row) == key) {
                    append(section->tab, row, i, tab_used);
                    break;
                }
            }
        }
        if (section->remaining)
            for (unsigned int row = 0; row < native_count; ++row)
                append(section->tab, row, i, tab_used);
    }
    x70_free(used);
    /* The rail's tabs keep their order down the list: a section placed among an
     * earlier tab's (EXPOSURE between the two image quality sections) counts as
     * that tab's. */
    for (unsigned int row = count; row-- > 1u;)
        if (rows[row].rail < rows[row - 1u].rail) rows[row - 1u].rail = rows[row].rail;
    return count;
}

const struct FM_XppFocalShootingRow *FM_XppFocal_shootingRow(unsigned int index)
{
    return index < count ? &rows[index] : 0;
}

const char *FM_XppFocal_shootingHeading(unsigned int index)
{
    if (index >= count || (index && rows[index].section == rows[index - 1].section)) return 0;
    return sections[rows[index].section].title;
}
