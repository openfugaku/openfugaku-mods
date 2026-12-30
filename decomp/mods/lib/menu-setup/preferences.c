#include "fm_event.h"
#include "x70_menu_setup.h"
#include "x70_settings.h"
#include "x70_menu.h"
#include "x70mod.h"
#include "../settings/generated/menu.generated.h"

extern int x70_menu_style_has_focalized_ui(void) __attribute__((weak));
extern const unsigned char x70_menu_style_focalized_only __attribute__((weak));
extern int x70_menu_style_has_themes(void) __attribute__((weak));
extern int x70_menu_style_has_extra_themes(void) __attribute__((weak));
extern void menu_style_choice_icon(const struct x70_menu_item *, unsigned int,
                                   int, int, int) __attribute__((weak));
extern struct x70_menu_node ui_setup_menu_node;

/* Matches the schema default (schemas/menu.schema.json) before SETTINGS.JSN loads. */
X70_SHARED volatile int x70_menu_style_selected = X70_MENU_STYLE_FUJIMOD;
/* The style SETTINGS.JSN holds, which this build may not link. Only a choice
 * made here replaces it, so another build finds its style again. */
X70_SHARED static int saved_style = X70_MENU_STYLE_FUJIMOD;
/* QUICK START window in seconds, 0 for OFF (lib/quick-start). Saved here so
 * it needs no settings owner of its own. */
X70_SHARED volatile int x70_quick_start_seconds;
char x70_menu_settings_buffer[512];

static const char *const names[] = {
    "stock", "x100vi", "cupertino", "teenage", "eva01", "fujimod",
};
static const char *const labels[] = {
    "STOCK", "X100VI", "CUPERTINO", "TEENAGE", "EVA-01", "FUJIMOD",
};

static int focalized_only(void)
{
    return &x70_menu_style_focalized_only && x70_menu_style_focalized_only;
}

static int available(unsigned int style)
{
    if (focalized_only()) return style == X70_MENU_STYLE_FUJIMOD;
    if (style == X70_MENU_STYLE_STOCK) return 1;
    if (style == X70_MENU_STYLE_FUJIMOD)
        return x70_menu_style_has_focalized_ui && x70_menu_style_has_focalized_ui();
    if (style == X70_MENU_STYLE_X100VI)
        return x70_menu_style_has_themes && x70_menu_style_has_themes();
    return style < X70_MENU_STYLE_FUJIMOD &&
        x70_menu_style_has_extra_themes && x70_menu_style_has_extra_themes();
}

static unsigned int count(const struct x70_menu_item *item)
{
    (void)item;
    return available(X70_MENU_STYLE_STOCK) + available(X70_MENU_STYLE_FUJIMOD) + available(X70_MENU_STYLE_X100VI) +
        3u * available(X70_MENU_STYLE_CUPERTINO);
}

enum x70_menu_style x70_menu_style_choice(unsigned int index)
{
    if (available(X70_MENU_STYLE_FUJIMOD)) {
        if (!index) return X70_MENU_STYLE_FUJIMOD;
        --index;
    }
    return index;
}

static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    return index < count(item) ? labels[x70_menu_style_choice(index)] : "";
}

static const char *name(const struct x70_menu_item *item, unsigned int index)
{
    return index < count(item) ? names[x70_menu_style_choice(index)] : "";
}

static int current(const struct x70_menu_item *item)
{
    unsigned int index;
    for (index = 0; index < count(item); ++index)
        if ((int)x70_menu_style_choice(index) == x70_menu_style_selected) return (int)index;
    return -1;
}

static void apply(const struct x70_menu_item *item, unsigned int index)
{
    if (index >= count(item)) return;
    x70_menu_style_set(x70_menu_style_choice(index));
}

void x70_menu_style_set(enum x70_menu_style style)
{
    if (!available(style)) return;
    saved_style = x70_menu_style_selected = (int)style;
    FM_NativeSettingsRequestSave(&x70_menu_settings, 0);
    x70_menu_redraw();
    FM_MenuStyleChanged_emit();
}
FM_NOTICE_EVENT_DEFINE(FM_MenuStyleChanged);

/* One linked style is no choice: the row exists only with several. The
 * walkthrough compiler reads the same X70_MENU_LINKED_CHOICE providers. */
static int visible(const struct x70_menu_item *item)
{
    return count(item) > 1;
}

static const struct x70_menu_choices choices = {count, label, current, apply};
X70_MENU_ITEM(menu_style_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x110, .label = "MENU STYLE",
    .file = &x70_menu_settings, .value = &x70_menu_style_selected,
    .dynamic_choices = &choices, .choice_capacity = X70_MENU_STYLE_COUNT,
    .visible = visible,
    .choice_name = name,
    .choice_icon = menu_style_choice_icon,
    .choice_bitmaps = X70_BITMAP_SWATCHES(X70_MENU_STYLE_COUNT,8),
    .choice_description = "Press side fn button to toggle FUJIMOD menu style",
};
/* Offered in count()'s order: FUJIMOD with Focalized UI, STOCK, then the four
 * menu-theme styles. */
X70_MENU_LINKED_CHOICE(menu_style_item, 0, x70_menu_style_has_focalized_ui, "FUJIMOD");
X70_MENU_LINKED_CHOICE(menu_style_item, 1, &menu_style_item, "STOCK");
X70_MENU_LINKED_CHOICE(menu_style_item, 2, x70_menu_style_has_themes, "X100VI");
X70_MENU_LINKED_CHOICE(menu_style_item, 3, x70_menu_style_has_extra_themes, "CUPERTINO");
X70_MENU_LINKED_CHOICE(menu_style_item, 4, x70_menu_style_has_extra_themes, "TEENAGE");
X70_MENU_LINKED_CHOICE(menu_style_item, 5, x70_menu_style_has_extra_themes, "EVA-01");

X70_MENU_LINKED_EXCLUSIVE_CHOICE(menu_style_item, 0, &x70_menu_style_focalized_only, "FUJIMOD");

static int decode(const char *text, int length)
{
    settings_menu_t candidate;
    if (json_parse_settings_menu_with_len(text, length, &candidate)) return -22;
    saved_style = candidate.style - 1;
    x70_menu_style_selected = focalized_only() ? X70_MENU_STYLE_FUJIMOD :
        available(saved_style) ? saved_style : X70_MENU_STYLE_STOCK;
    /* Minutes on the card; any other value is OFF. */
    x70_quick_start_seconds = candidate.quick_start == 10 ? X70_QUICK_START_10_MIN :
                              candidate.quick_start == 23 ? X70_QUICK_START_23_MIN : 0;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_menu_t candidate;
    json_defaults_settings_menu(&candidate);
    candidate.style = saved_style + 1;
    candidate.quick_start = x70_quick_start_seconds == X70_QUICK_START_10_MIN ? 10 :
                            x70_quick_start_seconds == X70_QUICK_START_23_MIN ? 23 : 0;
    return json_emit_settings_menu(&candidate, 0, writer);
}

X70_SHARED struct x70_settings_file x70_menu_settings =
    X70_SETTINGS_SECTION("menu", decode, encode, x70_menu_settings_buffer,
                         sizeof x70_menu_settings_buffer, 0);

/* Registered before stock restores its settings, so the SD boot loader's copy
 * of SETTINGS.JSN decodes now and MENU opens in the saved style from the
 * first press. Decoded at FM_BootScreenOn, the style arrived from the settings
 * run after live view took MENU on the X70: the first press opened the
 * FUJIMOD menu and a saved STOCK then replaced it, leaving touch shooting
 * live under the stock menu (2026-11-11). Decoding only stores values. */
static void start_preferences(void)
{
    x70_menu_style_selected = available(X70_MENU_STYLE_FUJIMOD) ?
        X70_MENU_STYLE_FUJIMOD : X70_MENU_STYLE_STOCK;
    (void)x70_settings_register(&x70_menu_settings, 300);
}
FM_ON(FM_BootSettings, start_preferences);

/* Shared codecs remain callable for section validation and export tools. */
X70_TOOL_ENTRY(x70_settings_parse);
X70_TOOL_ENTRY(x70_settings_format);
