/* The production registry and SETTING CONTROL codec on the host, with
 * test owners standing in for the mods. */
#include <assert.h>
#include <string.h>
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_custom_setting.h"
#include "fm_custom_setting_fields.generated.h"

/* The full feature registry is not part of this host check. No feature is
 * hidden in this fixture, so all ten owner declarations remain available. */
int fm_feature_hidden(unsigned int key)
{
    (void)key;
    return 0;
}

/* ---- Owners: live values per setting, and what each call did. ---- */
static int live[FM_CUSTOM_SETTINGS][FM_CUSTOM_SETTING_VALUES_MAX];
static int unavailable[FM_CUSTOM_SETTINGS], applied[FM_CUSTOM_SETTINGS], persisted[FM_CUSTOM_SETTINGS];
static int released, restored_exactly;

static int current_of(unsigned int id, int *values)
{
    unsigned int i;
    if (unavailable[id]) return 0;
    for (i = 0; i < fm_custom_setting_formats[id].count; ++i) values[i] = live[id][i];
    return 1;
}
static void apply_to(unsigned int id, const int *values, int persist)
{
    unsigned int i;
    for (i = 0; i < fm_custom_setting_formats[id].count; ++i) live[id][i] = values[i];
    unavailable[id] = 0;
    ++applied[id];
    persisted[id] += persist;
}
/* Each value's menu row: any distinct address stands for one. */
static const char menu_rows[FM_CUSTOM_SETTING_VALUES_MAX];
static const struct FM_CustomValue labels[FM_CUSTOM_SETTING_VALUES_MAX] = {
    {"A", "A", 0, &menu_rows[0], 0}, {"B", "B", 0, &menu_rows[1], 0}, {"C", "C", 0, &menu_rows[2], 0},
    {"D", "D", 0, &menu_rows[3], 0}, {"E", "E", 0, &menu_rows[4], 0}};
#define PLAIN(id, title) \
    static int id##_current(int *values) { return current_of(FM_CUSTOM_SETTING_ID_##id, values); } \
    static void id##_apply(const int *values, int persist) { apply_to(FM_CUSTOM_SETTING_ID_##id, values, persist); }
FM_CUSTOM_SETTING_IDS(PLAIN)
#undef PLAIN
/* GRAIN EFFECT: OFF has no size, and AUTO (unavailable) survives a preview. */
static void grain_canonical(int *values) { if (!values[0]) values[1] = 0; }
static unsigned int grain_snapshot(void)
{ return (unsigned int)live[FM_CUSTOM_GRAIN_EFFECT][0] | (unsigned int)unavailable[FM_CUSTOM_GRAIN_EFFECT] << 8; }
static void grain_restore(unsigned int state)
{
    live[FM_CUSTOM_GRAIN_EFFECT][0] = (int)(state & 255u);
    unavailable[FM_CUSTOM_GRAIN_EFFECT] = (int)(state >> 8);
    ++restored_exactly;
}
/* D RANGE PRIORITY holds stock settings: a recall releases it first. */
static void priority_release(void) { ++released; live[FM_CUSTOM_D_RANGE_PRIORITY][0] = 0; }
FM_CUSTOM_SETTING(grain_effect) = {.values = labels, .current = grain_effect_current, .apply = grain_effect_apply,
    .canonical = grain_canonical, .snapshot = grain_snapshot, .restore = grain_restore};
FM_CUSTOM_SETTING(color_chrome) = {.values = labels, .current = color_chrome_current, .apply = color_chrome_apply};
FM_CUSTOM_SETTING(halation) = {.values = labels, .current = halation_current, .apply = halation_apply};
FM_CUSTOM_SETTING(clarity) = {.values = labels, .current = clarity_current, .apply = clarity_apply};
FM_CUSTOM_SETTING(smooth_skin) = {.values = labels, .current = smooth_skin_current, .apply = smooth_skin_apply};
FM_CUSTOM_SETTING(light_leaks) = {.values = labels, .current = light_leaks_current, .apply = light_leaks_apply};
FM_CUSTOM_SETTING(d_range_priority) = {.values = labels, .current = d_range_priority_current,
    .apply = d_range_priority_apply, .release = priority_release};
FM_CUSTOM_SETTING(film_borders) = {.values = labels, .current = film_borders_current, .apply = film_borders_apply};
FM_CUSTOM_SETTING(negative) = {.values = labels, .current = negative_current, .apply = negative_apply};
FM_CUSTOM_SETTING(date_stamp) = {.values = labels, .current = date_stamp_current, .apply = date_stamp_apply};
FM_CUSTOM_SETTING(matte) = {.values = labels, .current = matte_current, .apply = matte_apply};

/* ---- The settings library, as far as the registry uses it. ---- */
static int started;
int x70_settings_start(struct x70_settings_file *file, int period)
{ assert(file == &FM_CustomSetting_controlSettings && period == 300); ++started; return 0; }
extern void (*const FM_BootScreenOn_control_boot)(void);

static int decode(const char *text) { return FM_CustomSetting_controlSettings.decode(text, (int)strlen(text)); }
static const char *encode(void)
{
    static char out[256];
    struct x70_json_writer writer = X70_JSON_WRITER(out, sizeof out);
    assert(FM_CustomSetting_controlSettings.encode(&writer) == 0);
    out[writer.length] = 0;
    return out;
}

static void reset(void)
{
    memset(live, 0, sizeof live); memset(unavailable, 0, sizeof unavailable);
    memset(applied, 0, sizeof applied); memset(persisted, 0, sizeof persisted);
    released = restored_exactly = 0;
    assert(decode("{}") == 1);
}

int main(void)
{
    struct FM_CustomValues values, other;
    struct FM_CustomSnapshot snapshot;
    struct FM_CustomSet set;
    int pair[FM_CUSTOM_SETTING_VALUES_MAX];
    unsigned int id;

    /* The rows hold their defaults before the section loads, whoever asks first. */
    assert(FM_CustomSetting_isGlobal(FM_CUSTOM_DATE_STAMP) && FM_CustomSetting_isGlobal(FM_CUSTOM_FILM_BORDERS) &&
           FM_CustomSetting_isGlobal(FM_CUSTOM_NEGATIVE));
    for (id = FM_CUSTOM_GRAIN_EFFECT; id <= FM_CUSTOM_D_RANGE_PRIORITY; ++id) assert(FM_CustomSetting_controlled(id));
    assert(!FM_CustomSetting_controlled(FM_CUSTOM_DATE_STAMP) && !FM_CustomSetting_controlled(FM_CUSTOM_SETTINGS));
    FM_BootScreenOn_control_boot();
    assert(started == 1 && FM_CustomSetting_owner(FM_CUSTOM_HALATION) && !FM_CustomSetting_owner(FM_CUSTOM_SETTINGS));

    /* The section: defaults omitted, both values of a row, strict input. */
    assert(!strcmp(encode(), "{}"));
    assert(decode("{\"date_stamp\":\"from_custom_setting\",\"clarity\":\"global\"}") == 1);
    assert(FM_CustomSetting_controlled(FM_CUSTOM_DATE_STAMP) && !FM_CustomSetting_controlled(FM_CUSTOM_CLARITY));
    assert(!strcmp(encode(), "{\"clarity\":\"global\",\"date_stamp\":\"from_custom_setting\"}"));
    assert(decode("{\"date_stamp\":\"global\",\"clarity\":\"from_custom_setting\"}") == 1 && !strcmp(encode(), "{}"));
    assert(decode("{\"date_stamp\":\"from_custom_settin\\u0067\"}") == 1);
    assert(!strcmp(encode(), "{\"date_stamp\":\"from_custom_setting\"}"));
    assert(decode("{\"date_stamp\":\"from_custom_setting\\u0000\"}") == -22);
    assert(decode("{\"date_stamp\":\"from_custom_setting_extra\"}") == -22);
    assert(FM_CustomSetting_controlled(FM_CUSTOM_DATE_STAMP));
    assert(decode("{}") == 1);
    assert(decode("{\"date_stamp\":\"FROM CUSTOM SETTING\"}") == -22 && decode("{\"shutter\":\"global\"}") == -22 &&
           decode("{\"date_stamp\":1}") == -22 && decode("[]") == -22);
    assert(FM_CustomSetting_isGlobal(FM_CUSTOM_DATE_STAMP));   /* a refused section changes nothing */

    /* This fixture is an EXR II build: an XPP-only setting is not one of its rows. */
    assert(decode("{\"mist\":\"global\"}") == -22);
    assert(decode("{}") == 1);

    /* A menu marks the rows of controlled settings only. */
    assert(FM_CustomSettings_row(FM_CUSTOM_VALUE_HALATION_COLOR) == &menu_rows[1]);
    assert(FM_CustomSettings_hasRow(&menu_rows[1]) && !FM_CustomSettings_hasRow(&menu_rows[3]) && !FM_CustomSettings_hasRow(0));
    assert(!FM_CustomSettings_row(FM_CUSTOM_VALUE_DATE_STAMP) && !FM_CustomSettings_row(FM_CUSTOM_VALUES));
    assert(decode("{\"date_stamp\":\"from_custom_setting\",\"halation\":\"global\"}") == 1);
    assert(FM_CustomSettings_row(FM_CUSTOM_VALUE_DATE_STAMP_CORNER) == &menu_rows[3] &&
           !FM_CustomSettings_row(FM_CUSTOM_VALUE_HALATION_COLOR));
    assert(FM_CustomSettings_hasRow(&menu_rows[3]) && !FM_CustomSettings_hasRow(&menu_rows[1]));

    /* Capture reads the controlled settings and leaves the others as given. */
    reset();
    live[FM_CUSTOM_HALATION][0] = 3; live[FM_CUSTOM_HALATION][1] = 2;
    live[FM_CUSTOM_CLARITY][0] = -4;
    live[FM_CUSTOM_DATE_STAMP][0] = 1;
    FM_CustomValues_defaults(&values);
    values.value[FM_CUSTOM_VALUE_DATE_STAMP_STYLE] = 2;
    assert(FM_CustomSettings_capture(&values, &set) == 0 && !FM_BITS_ANY(set));
    assert(values.value[FM_CUSTOM_VALUE_HALATION_STRENGTH] == 3 && values.value[FM_CUSTOM_VALUE_HALATION_COLOR] == 2 &&
           values.value[FM_CUSTOM_VALUE_CLARITY] == -4);
    assert(values.value[FM_CUSTOM_VALUE_DATE_STAMP] == 0 && values.value[FM_CUSTOM_VALUE_DATE_STAMP_STYLE] == 2);
    assert(FM_CustomSettings_differences(&values, &set) == 0 && !FM_BITS_ANY(set));

    /* A live state with no carried form is reported by capture, held as the
     * defaults, and is not a difference: nothing could be saved for it. */
    unavailable[FM_CUSTOM_GRAIN_EFFECT] = 1;
    assert(FM_CustomSettings_capture(&values, &set) == 1 && FM_BITS_TEST(set, FM_CUSTOM_GRAIN_EFFECT));
    FM_BITS_CLEAR(set, FM_CUSTOM_GRAIN_EFFECT);
    assert(!FM_BITS_ANY(set));
    assert(values.value[FM_CUSTOM_VALUE_GRAIN_ROUGHNESS] == 0 && FM_CustomSettings_differences(&values, NULL) == 0);
    unavailable[FM_CUSTOM_GRAIN_EFFECT] = 0;

    /* Differences: the controlled settings that differ; equal forms compare equal. */
    other = values;
    other.value[FM_CUSTOM_VALUE_CLARITY] = 2;
    other.value[FM_CUSTOM_VALUE_DATE_STAMP] = 1 - values.value[FM_CUSTOM_VALUE_DATE_STAMP];
    other.value[FM_CUSTOM_VALUE_GRAIN_SIZE] = 1;                 /* OFF / LARGE is OFF */
    assert(FM_CustomSettings_differences(&other, &set) == 1 && FM_BITS_TEST(set, FM_CUSTOM_CLARITY));
    FM_BITS_CLEAR(set, FM_CUSTOM_CLARITY);
    assert(!FM_BITS_ANY(set));

    /* A recall releases, then applies every controlled setting; GLOBAL ones are untouched. */
    FM_CustomSettings_release();
    assert(released == 1);
    other.value[FM_CUSTOM_VALUE_D_RANGE_PRIORITY] = 2;
    FM_CustomSettings_apply(&other, 1, FM_CUSTOM_RECALL);
    assert(live[FM_CUSTOM_CLARITY][0] == 2 && persisted[FM_CUSTOM_CLARITY] == 1 && live[FM_CUSTOM_D_RANGE_PRIORITY][0] == 2);
    assert(applied[FM_CUSTOM_DATE_STAMP] == 0 && live[FM_CUSTOM_DATE_STAMP][0] == 1);
    assert(FM_CustomSettings_differences(&other, &set) == 0 && !FM_BITS_ANY(set));

    /* A development applies the effects only, without saving. */
    reset();
    FM_CustomValues_defaults(&values);
    values.value[FM_CUSTOM_VALUE_HALATION_STRENGTH] = 4;
    values.value[FM_CUSTOM_VALUE_D_RANGE_PRIORITY] = 3;
    FM_CustomSettings_snapshot(&snapshot, FM_CUSTOM_DEVELOPMENT);
    FM_CustomSettings_apply(&values, 0, FM_CUSTOM_DEVELOPMENT);
    assert(live[FM_CUSTOM_HALATION][0] == 4 && persisted[FM_CUSTOM_HALATION] == 0);
    assert(applied[FM_CUSTOM_D_RANGE_PRIORITY] == 0 && released == 0);
    FM_CustomSettings_restore(&snapshot);
    assert(live[FM_CUSTOM_HALATION][0] == 0 && applied[FM_CUSTOM_D_RANGE_PRIORITY] == 0);

    /* A preview's restore: carried values (a negative minimum included) for a
     * plain owner, the owner's exact state where it gives one. */
    reset();
    live[FM_CUSTOM_CLARITY][0] = -5;
    live[FM_CUSTOM_LIGHT_LEAKS][0] = 2; live[FM_CUSTOM_LIGHT_LEAKS][1] = 1; live[FM_CUSTOM_LIGHT_LEAKS][2] = 1;
    unavailable[FM_CUSTOM_GRAIN_EFFECT] = 1;
    FM_CustomSettings_snapshot(&snapshot, FM_CUSTOM_RECALL);
    FM_CustomValues_defaults(&values);
    values.value[FM_CUSTOM_VALUE_CLARITY] = 5;
    FM_CustomSettings_apply(&values, 0, FM_CUSTOM_RECALL);
    assert(live[FM_CUSTOM_CLARITY][0] == 5 && live[FM_CUSTOM_LIGHT_LEAKS][0] == 0 && !unavailable[FM_CUSTOM_GRAIN_EFFECT]);
    FM_CustomSettings_restore(&snapshot);
    assert(live[FM_CUSTOM_CLARITY][0] == -5 && live[FM_CUSTOM_LIGHT_LEAKS][0] == 2 && live[FM_CUSTOM_LIGHT_LEAKS][1] == 1 &&
           live[FM_CUSTOM_LIGHT_LEAKS][2] == 1);
    assert(unavailable[FM_CUSTOM_GRAIN_EFFECT] == 1 && restored_exactly == 1);
    assert(persisted[FM_CUSTOM_CLARITY] == 0);

    /* One setting: values outside the schema's range are refused. */
    reset();
    pair[0] = 5; pair[1] = 0;
    assert(!FM_CustomSetting_apply(FM_CUSTOM_HALATION, pair, 0) && applied[FM_CUSTOM_HALATION] == 0);
    pair[0] = 4; pair[1] = 2; pair[2] = 0;
    assert(FM_CustomSetting_apply(FM_CUSTOM_HALATION, pair, 1) && persisted[FM_CUSTOM_HALATION] == 1);
    assert(FM_CustomSetting_current(FM_CUSTOM_HALATION, pair) && pair[0] == 4 && pair[1] == 2);

    /* Copying the settings in a set. */
    FM_CustomValues_defaults(&values); FM_CustomValues_defaults(&other);
    other.value[FM_CUSTOM_VALUE_HALATION_COLOR] = 1; other.value[FM_CUSTOM_VALUE_CLARITY] = 3;
    FM_BITS_ZERO(set);
    FM_BITS_SET(set, FM_CUSTOM_HALATION);
    FM_CustomValues_copy(&values, &other, &set);
    assert(values.value[FM_CUSTOM_VALUE_HALATION_COLOR] == 1 && values.value[FM_CUSTOM_VALUE_CLARITY] == 0);

    /* An old file never named MATTE. A saved OFF is an explicit value and a
     * recall or preview must carry both ratio components at full precision. */
    reset();
    settings_recipe_t recipe = {.matte = {.enabled = SETTINGS_RECIPE_MATTE_ENABLED_INHERIT}};
    const int ratio = (int)((uint32_t)65535 << 16 | 32768u);
    const int saved[] = {0, 2, 5, 1, ratio};
    const int current[] = {1, 1, 2, 0, (16 << 16) | 9};
    memcpy(live[FM_CUSTOM_MATTE], current, sizeof current);
    FM_CustomValues_defaults(&values);
    assert(fm_custom_value_read(&recipe, FM_CUSTOM_VALUE_MATTE_ENABLED) == -1);
    assert(!FM_CustomValues_has(&values, FM_CUSTOM_MATTE));
    FM_CustomSettings_apply(&values, 1, FM_CUSTOM_RECALL);
    assert(!applied[FM_CUSTOM_MATTE] && !memcmp(live[FM_CUSTOM_MATTE], current, sizeof current));
    (void)FM_CustomSettings_differences(&values, &set);
    assert(!FM_BITS_TEST(set, FM_CUSTOM_MATTE));

    for (id = 0; id < sizeof saved / sizeof saved[0]; ++id) {
        unsigned int value = FM_CUSTOM_VALUE_MATTE_ENABLED + id;
        fm_custom_value_write(&recipe, value, saved[id]);
        FM_CustomValues_set(&values, value, fm_custom_value_read(&recipe, value));
    }
    assert(recipe.matte.ratio.width == 65535 && recipe.matte.ratio.height == 32768);
    assert(FM_CustomValues_has(&values, FM_CUSTOM_MATTE));
    FM_CustomSettings_snapshot(&snapshot, FM_CUSTOM_RECALL);
    FM_CustomSettings_apply(&values, 1, FM_CUSTOM_RECALL);
    assert(persisted[FM_CUSTOM_MATTE] == 1 && !memcmp(live[FM_CUSTOM_MATTE], saved, sizeof saved));
    assert(!FM_CustomValue_valid(FM_CUSTOM_VALUE_MATTE_RATIO, 16 << 16));
    FM_CustomSettings_restore(&snapshot);
    assert(!memcmp(live[FM_CUSTOM_MATTE], current, sizeof current));
    return 0;
}
