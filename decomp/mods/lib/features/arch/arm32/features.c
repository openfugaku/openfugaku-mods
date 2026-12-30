/* One hidden-feature set over the features linked into this image, saved as
 * mods.hidden in SETTINGS.JSN. Without a saved set the build's defaults
 * apply: the profile's hidden features, none in a release build. */
#include "fm_features.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_visibility.h"
#include "x70mod.h"

/* Gates read the set from both cores. It spans the whole capacity: unused
 * keys stay above every real key (ascending), and unused defaults (0) name
 * no feature. */
X70_SHARED static unsigned int keys[FM_FEATURES_CAPACITY] = {[0 ... FM_FEATURES_CAPACITY - 1] = ~0u};
X70_SHARED static unsigned int defaults[FM_FEATURES_CAPACITY];
X70_SHARED static unsigned int bits[(FM_FEATURES_CAPACITY + 31) / 32];
X70_SHARED static struct x70_visibility_stored stored;
X70_SHARED static unsigned int count, default_count;
X70_SHARED volatile unsigned int fm_features_hidden_count;
static jsmntok_t tokens[FM_FEATURES_CAPACITY + X70_VISIBILITY_MAX_KEPT + 3] X70_JSON_SCRATCH(features_tokens);
static char settings_buffer[512];

FM_NOTICE_EVENT_DEFINE(FM_FeaturesChanged);

static int installed(unsigned int key) { (void)key; return 1; }
static void count_hidden(void)
{
    unsigned int k, hidden = 0;
    for (k = 0; k < count; ++k) hidden += !!(bits[k / 32] & (1u << (k % 32)));
    fm_features_hidden_count = hidden;
}
/* lib/menu's replaced stock rows (absent on bodies whose menu library has none). */
void x70_menu_features_changed(void) __attribute__((weak));
static void publish(void)
{
    count_hidden();
    if (x70_menu_features_changed) x70_menu_features_changed();
    FM_FeaturesChanged_emit();
}
static const struct x70_visibility set = {
    .keys = keys, .count = FM_FEATURES_CAPACITY, .hidden = bits, .stored = &stored, .defaults = defaults,
    .default_count = FM_FEATURES_CAPACITY, .tokens = tokens,
    .token_count = FM_FEATURES_CAPACITY + X70_VISIBILITY_MAX_KEPT + 3, .installed = installed, .publish = publish
};

/* Gates call this on every use, without the set's callbacks. */
int fm_feature_hidden(unsigned int key)
{
    unsigned int low = 0, high = count;
    while (low < high) {
        const unsigned int k = (low + high) / 2u;
        if (keys[k] == key) return !!(bits[k / 32] & (1u << (k % 32)));
        if (keys[k] < key) low = k + 1u;
        else high = k;
    }
    return 0;
}

/* Static feature identity/default metadata, independent of runtime menu rows. */
extern const unsigned int __fm_feature_registry_start[], __fm_feature_registry_end[];

/* FM_BootSettings, before SETTINGS.JSN loads: keys ascending, the bits
 * the build's defaults. Never through the set: no publication yet. */
static void add(unsigned int key, unsigned int hidden_by_default)
{
    unsigned int k;
    for (k = 0; k < count; ++k) if (keys[k] == key) return;
    if (count == FM_FEATURES_CAPACITY) return;
    for (k = count; k && keys[k - 1] > key; --k) keys[k] = keys[k - 1];
    keys[k] = key;
    ++count;
    if (hidden_by_default) defaults[default_count++] = key;
}
static void register_features(void)
{
    const unsigned int *registration;
    unsigned int k, d;
    for (registration = __fm_feature_registry_start; registration < __fm_feature_registry_end; ++registration)
        add(*registration & ~FM_FEATURE_HIDDEN_BY_DEFAULT, *registration & FM_FEATURE_HIDDEN_BY_DEFAULT);
    for (k = 0; k < count; ++k)
        for (d = 0; d < default_count; ++d)
            if (keys[k] == defaults[d]) bits[k / 32] |= 1u << (k % 32);
    count_hidden();
}
FM_ON(FM_BootSettings, register_features);

static int decode(const char *text, int length)
{
    return FM_VisibilityDecode(&set, text, length, x70_json_report);
}
static int encode(struct x70_json_writer *writer) { return x70_visibility_encode(&set, writer); }
X70_SHARED static struct x70_settings_file settings =
    X70_SETTINGS_SECTION("mods", decode, encode, settings_buffer, sizeof settings_buffer, 0);

static unsigned int choice_count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *choice_label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index ? "HIDE" : "SHOW"; }
static unsigned int row_key(const struct x70_menu_item *item) { return item->context & ~FM_FEATURE_HIDDEN_BY_DEFAULT; }
static int current(const struct x70_menu_item *item) { return fm_feature_hidden(row_key(item)); }
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    if (!x70_visibility_set_hidden(&set, row_key(item), index != 0)) {
        FM_NativeSettingsRequestSave(&settings, 0);
        x70_menu_redraw_after_choice_close(item);
    }
}
const struct x70_menu_choices fm_feature_choices = {choice_count, choice_label, current, apply};

#ifdef FM_XT20_STOCK_MENU
XPP_MENU_TEXT(fm_feature_on, "ON");
XPP_MENU_TEXT(fm_feature_off, "OFF");

unsigned int fm_feature_display_value(const struct x70_menu_item *item)
{
    return current(item) ? XPP_MENU_TEXT_WORD(fm_feature_off) : XPP_MENU_TEXT_WORD(fm_feature_on);
}

int fm_feature_display_toggle(const struct x70_menu_item *item, int event)
{
    if (event == 0x10) {
        apply(item, !current(item));
        x70_menu_redraw();
    }
    return 0;
}
#define FEATURE_DISPLAY "FEATURE DISPLAY"
#else
#define FEATURE_DISPLAY "HIDE FEATURES"
#endif

#ifdef XP4_TARGET
/* lib/menu's item section: every feature row in the image. The feature registry
 * above is identity and defaults only; the rows are what pages list. */
extern const struct x70_menu_item __x70_menu_items_start[], __x70_menu_items_end[];
/* The feature rows' labels and the hidden set, for pages that list the features themselves. */
unsigned int fm_features_count(void) { return count; }
const char *fm_feature_label_at(unsigned int index)
{
    const struct x70_menu_item *item;
    for (item = __x70_menu_items_start; index < count && item < __x70_menu_items_end; ++item)
        if (item->dynamic_choices == &fm_feature_choices && row_key(item) == keys[index])
            return item->label;
    return "";
}
int fm_feature_hidden_at(unsigned int index)
{
    return index < count && !!(bits[index / 32] & (1u << (index % 32)));
}
int fm_feature_set_hidden_at(unsigned int index, int hidden)
{
    if (index >= count || x70_visibility_set_hidden(&set, keys[index], hidden != 0)) return 0;
    FM_NativeSettingsRequestSave(&settings, 0);
    return 1;
}
#endif

/* SET-UP > FUJIMOD SET-UP opens the page in builds with Focalized UI's
 * set-up body; other builds open it from SHOOTING MENU > FUJIMOD. The
 * X-Processor 4 bodies open it from a SET-UP section row. */
extern const struct x70_menu_item fujimod_page_item __attribute__((weak));
static const struct x70_menu_page page = {.title = FEATURE_DISPLAY};
#ifdef XP4_TARGET
/* These bodies have no FUJIMOD page, and lib/menu/xpp serves pages only from
 * SET-UP lists: the page is a SET-UP section row, as DEVTOOLS (key 0x170) and
 * HIDE FILMS (0x16f) are. Key 0x174: after the other mod section rows. */
extern struct x70_menu_node ui_setup_menu_node;
/* A menu renderer that lists HIDE FEATURES in a page of its own (Focalized UI's FUJIMOD
 * SET-UP) defines this, and the SET-UP row stays out of the stock list. */
extern const unsigned char fm_features_listed_by_renderer __attribute__((weak));
static int setup_row_visible(const struct x70_menu_item *item)
{
    (void)item;
    return !&fm_features_listed_by_renderer;
}
X70_MENU_ITEM(fm_features_page_item, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x174, .label = FEATURE_DISPLAY, .page = &page,
    .visible = setup_row_visible
};
#else
X70_MENU_ITEM(fm_features_page_item, PAGE) = {.label = FEATURE_DISPLAY, .page = &page};
#endif
X70_MENU_COMPUTED_ROWS(fm_features_page_item);
#ifdef XP4_TARGET
#elif defined(XPP_TARGET)
/* These bodies use the SHOOTING MENU page when selected. The weak parent
 * is optional: smaller builds omit this row before menu validation. */
X70_MENU_ITEM(fm_features_shooting_row, PAGE) = {
    .parent_item = &fujimod_page_item, .key = 0x1a4, .label = FEATURE_DISPLAY,
    .open_page = &fm_features_page_item, .optional_parent = 1
};
#else
X70_MENU_ITEM(fm_features_shooting_row, PAGE) = {
    .parent_item = &fujimod_page_item, .key = 0x1a4, .label = "HIDE FEATURES",
    .open_page = &fm_features_page_item
};
#endif

void fm_features_start(void) { x70_settings_start(&settings, 300); }
FM_ON(FM_BootScreenOn, fm_features_start);
