/* The registry of settings CUSTOM SETTINGS carries and the SETTING CONTROL
 * choice for each (DESIGN.md). */
#include <stdint.h>
#include <string.h>
#include "fm_event.h"
#include "x70mod.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_json_choices.h"
#include "fm_custom_setting.h"

/* An owner is its mod's FM_CUSTOM_SETTING definition, present when the mod
 * is linked. */
#define OWNER(id, title) extern const struct FM_CustomSetting FM_CustomSetting_##id __attribute__((weak));
FM_CUSTOM_SETTING_IDS(OWNER)
#undef OWNER
#define OWNER(id, title) &FM_CustomSetting_##id,
static const struct FM_CustomSetting *const owners[FM_CUSTOM_SETTINGS] = { FM_CUSTOM_SETTING_IDS(OWNER) };
#undef OWNER
#define FEATURE(id, title) extern const unsigned int FM_CustomSettingFeature_##id __attribute__((weak));
FM_CUSTOM_SETTING_IDS(FEATURE)
#undef FEATURE
#define FEATURE(id, title) &FM_CustomSettingFeature_##id,
static const unsigned int *const features[FM_CUSTOM_SETTINGS] = { FM_CUSTOM_SETTING_IDS(FEATURE) };
#undef FEATURE
int fm_feature_hidden(unsigned int key) __attribute__((weak));
X70_SHARED volatile int FM_CustomSetting_global[FM_CUSTOM_SETTINGS];
X70_SHARED static int control_ready;

/* The rows hold their defaults until the section is read, whichever boot
 * handler asks first. */
static void control_defaults(void)
{
    unsigned int id;
    if (control_ready) return;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id)
        FM_CustomSetting_global[id] = fm_custom_setting_formats[id].global;
    control_ready = 1;
}

const struct FM_CustomSetting *FM_CustomSetting_owner(unsigned int id)
{
    if (id >= FM_CUSTOM_SETTINGS || !owners[id]) return 0;
    if (fm_feature_hidden && features[id] && *features[id] && fm_feature_hidden(*features[id])) return 0;
    return owners[id];
}

static struct FM_CustomSet lent;

void FM_CustomSettings_lend(const struct FM_CustomSet *settings)
{
    if (settings) lent = *settings;
    else FM_BITS_ZERO(lent);
}

int FM_CustomSetting_isGlobal(unsigned int id)
{
    control_defaults();
    return id < FM_CUSTOM_SETTINGS && FM_CustomSetting_global[id] != 0 && !FM_BITS_TEST(lent, id);
}

int FM_CustomSetting_controlled(unsigned int id)
{ return FM_CustomSetting_owner(id) && !FM_CustomSetting_isGlobal(id); }

const struct FM_CustomValue *FM_CustomValue_description(unsigned int value)
{
    unsigned int id = fm_custom_value_formats[value].setting;
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
    return owner && owner->values ? &owner->values[value - fm_custom_setting_formats[id].first] : 0;
}

const struct FM_CustomChoices *FM_CustomValue_choices(unsigned int value)
{
    const struct fm_custom_value_format *format = &fm_custom_value_formats[value];
    if (format->storage < FM_CUSTOM_WIDE_STORAGE) return 0;
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(format->setting);
    return owner ? owner->ratio_choices : 0;
}

int FM_CustomValue_count(unsigned int value)
{
    const struct fm_custom_value_format *format = &fm_custom_value_formats[value];
    const struct FM_CustomChoices *choices = FM_CustomValue_choices(value);
    return choices ? choices->count() : format->maximum - format->minimum + 1;
}

int FM_CustomValue_option(unsigned int value, int position)
{
    const struct FM_CustomChoices *choices = FM_CustomValue_choices(value);
    return choices ? choices->stored(position) :
        fm_custom_value_formats[value].minimum + position;
}

int FM_CustomValue_position(unsigned int value, int stored)
{
    const struct FM_CustomChoices *choices = FM_CustomValue_choices(value);
    return choices ? choices->position(stored) :
        stored - fm_custom_value_formats[value].minimum;
}

int FM_CustomValues_get(const struct FM_CustomValues *values, unsigned int value)
{
#if FM_CUSTOM_WIDE_VALUES
    unsigned int storage = fm_custom_value_formats[value].storage;
    if (storage >= FM_CUSTOM_WIDE_STORAGE) {
        int stored;
        memcpy(&stored, values->wide[storage - FM_CUSTOM_WIDE_STORAGE], sizeof stored);
        return stored;
    }
    value = storage;
#endif
    return values->value[value];
}

void FM_CustomValues_set(struct FM_CustomValues *values, unsigned int value, int stored)
{
#if FM_CUSTOM_WIDE_VALUES
    unsigned int storage = fm_custom_value_formats[value].storage;
    if (storage >= FM_CUSTOM_WIDE_STORAGE) {
        memcpy(values->wide[storage - FM_CUSTOM_WIDE_STORAGE], &stored, sizeof stored);
        return;
    }
    value = storage;
#endif
    values->value[value] = (signed char)stored;
}

int FM_CustomValues_has(const struct FM_CustomValues *values, unsigned int id)
{
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    return !format->preserve_if_missing || FM_CustomValues_get(values, format->first) >= 0;
}

int FM_CustomValue_valid(unsigned int value, int stored)
{
    const struct fm_custom_value_format *format = &fm_custom_value_formats[value];
    if (format->storage >= FM_CUSTOM_WIDE_STORAGE)
        return !!((uint32_t)stored >> 16) == !!(uint16_t)stored;
    return stored >= format->minimum && stored <= format->maximum;
}

const void *FM_CustomSettings_row(unsigned int value)
{
    unsigned int id;
    if (value >= FM_CUSTOM_VALUES) return 0;
    id = fm_custom_value_formats[value].setting;
    return FM_CustomSetting_controlled(id) ?
        owners[id]->values[value - fm_custom_setting_formats[id].first].row : 0;
}

int FM_CustomSettings_hasRow(const void *row)
{
    unsigned int id, i;
    if (!row) return 0;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!owners[id] || !owners[id]->values) continue;
        for (i = 0; i < fm_custom_setting_formats[id].count; ++i)
            if (owners[id]->values[i].row == row && FM_CustomSetting_controlled(id)) return 1;
    }
    return 0;
}

static void defaults(unsigned int id, int *values)
{
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    unsigned int i;
    for (i = 0; i < format->count; ++i) values[i] = fm_custom_value_formats[format->first + i].initial;
}

int FM_CustomSetting_current(unsigned int id, int *values)
{
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
    if (!owner || !values) return 0;
    defaults(id, values);
    if (!owner->current(values)) { defaults(id, values); return 0; }
    if (owner->canonical) owner->canonical(values);
    return 1;
}

static int in_range(unsigned int id, const int *values)
{
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    unsigned int i;
    for (i = 0; i < format->count; ++i)
        if (!FM_CustomValue_valid(format->first + i, values[i])) return 0;
    return 1;
}

int FM_CustomSetting_apply(unsigned int id, const int *values, int persist)
{
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
    if (!owner || !values || !in_range(id, values)) return 0;
    owner->apply(values, persist);
    return 1;
}

/* One setting's values out of, and into, the complete set. */
static void unpack(const struct FM_CustomValues *all, unsigned int id, int *values)
{
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    unsigned int i;
    for (i = 0; i < format->count; ++i) values[i] = FM_CustomValues_get(all, format->first + i);
}
static void pack(struct FM_CustomValues *all, unsigned int id, const int *values)
{
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    unsigned int i;
    for (i = 0; i < format->count; ++i) FM_CustomValues_set(all, format->first + i, values[i]);
}

void FM_CustomValues_defaults(struct FM_CustomValues *values)
{
    unsigned int i;
    if (!values) return;
    for (i = 0; i < FM_CUSTOM_VALUES; ++i) FM_CustomValues_set(values, i, fm_custom_value_formats[i].initial);
    for (i = 0; i < FM_CUSTOM_SETTINGS; ++i)
        if (fm_custom_setting_formats[i].preserve_if_missing)
            FM_CustomValues_set(values, fm_custom_setting_formats[i].first, -1);
}

int FM_CustomSettings_capture(struct FM_CustomValues *values, struct FM_CustomSet *uncarried)
{
    unsigned int id;
    int any = 0;
    int live[FM_CUSTOM_SETTING_VALUES_MAX];
    if (uncarried) FM_BITS_ZERO(*uncarried);
    if (!values) return 0;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!FM_CustomSetting_controlled(id)) continue;
        if (!FM_CustomSetting_current(id, live)) {
            any = 1;
            if (uncarried) FM_BITS_SET(*uncarried, id);
        }
        pack(values, id, live);
    }
    return any;
}

static int in_scope(unsigned int id, enum FM_CustomScope scope)
{
    return FM_CustomSetting_controlled(id) && (scope == FM_CUSTOM_RECALL || !owners[id]->release);
}

void FM_CustomSettings_release(void)
{
    unsigned int id;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id)
        if (FM_CustomSetting_controlled(id) && owners[id]->release) owners[id]->release();
}

void FM_CustomSettings_apply(const struct FM_CustomValues *values, int persist, enum FM_CustomScope scope)
{
    unsigned int id;
    int wanted[FM_CUSTOM_SETTING_VALUES_MAX];
    if (!values) return;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!in_scope(id, scope) || !FM_CustomValues_has(values, id)) continue;
        unpack(values, id, wanted);
        (void)FM_CustomSetting_apply(id, wanted, persist);
    }
}

int FM_CustomSettings_differences(const struct FM_CustomValues *values, struct FM_CustomSet *differing)
{
    unsigned int id;
    int any = 0;
    int live[FM_CUSTOM_SETTING_VALUES_MAX], wanted[FM_CUSTOM_SETTING_VALUES_MAX];
    if (differing) FM_BITS_ZERO(*differing);
    if (!values) return 0;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
        unsigned int count = fm_custom_setting_formats[id].count;
        if (!FM_CustomSetting_controlled(id) || !FM_CustomValues_has(values, id)) continue;
        unpack(values, id, wanted);
        if (owner->canonical) owner->canonical(wanted);
        /* A live state with no carried form cannot be saved, so it is not an
         * unsaved change. */
        if (FM_CustomSetting_current(id, live) && memcmp(live, wanted, count * sizeof live[0])) {
            any = 1;
            if (differing) FM_BITS_SET(*differing, id);
        }
    }
    return any;
}

void FM_CustomValues_copy(struct FM_CustomValues *to, const struct FM_CustomValues *from,
                          const struct FM_CustomSet *settings)
{
    unsigned int id;
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    if (!to || !from || !settings) return;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) if (FM_BITS_TEST(*settings, id)) {
        unpack(from, id, values);
        pack(to, id, values);
    }
}

/* An owner without its own snapshot is held as its carried values, one
 * byte each from the value's minimum. */
void FM_CustomSettings_snapshot(struct FM_CustomSnapshot *snapshot, enum FM_CustomScope scope)
{
    unsigned int id;
    if (!snapshot) return;
    memset(snapshot, 0, sizeof *snapshot);
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
        const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
        int live[FM_CUSTOM_SETTING_VALUES_MAX];
        unsigned int i, byte = 0;
        if (!in_scope(id, scope)) continue;
        if (owner->snapshot) snapshot->state[id] = owner->snapshot();
        else {
            if (!FM_CustomSetting_current(id, live)) continue;
            for (i = 0; i < format->count; ++i) {
                const struct fm_custom_value_format *value = &fm_custom_value_formats[format->first + i];
#if FM_CUSTOM_WIDE_VALUES
                if (value->storage >= FM_CUSTOM_WIDE_STORAGE) {
                    snapshot->state[FM_CUSTOM_SETTINGS + value->storage - FM_CUSTOM_WIDE_STORAGE] = live[i];
                    continue;
                }
#endif
                snapshot->state[id] |= (unsigned int)(live[i] - value->minimum) << 8 * byte++;
            }
        }
        snapshot->held |= 1u << id;
    }
}

void FM_CustomSettings_restore(const struct FM_CustomSnapshot *snapshot)
{
    unsigned int id;
    if (!snapshot) return;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
        const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
        int values[FM_CUSTOM_SETTING_VALUES_MAX];
        unsigned int i, byte = 0;
        if (!owner || !(snapshot->held & (1u << id))) continue;
        if (owner->restore) { owner->restore(snapshot->state[id]); continue; }
        for (i = 0; i < format->count; ++i) {
            const struct fm_custom_value_format *value = &fm_custom_value_formats[format->first + i];
#if FM_CUSTOM_WIDE_VALUES
            if (value->storage >= FM_CUSTOM_WIDE_STORAGE) {
                values[i] = (int)snapshot->state[FM_CUSTOM_SETTINGS + value->storage - FM_CUSTOM_WIDE_STORAGE];
                continue;
            }
#endif
            values[i] = (int)(snapshot->state[id] >> 8 * byte++ & 255u) + value->minimum;
        }
        owner->apply(values, 0);
    }
}

/* ---- The setting_control section: {"<id>": "global" | "from_custom_setting"},
 * rows at their default omitted. ---- */

static char control_buffer[384];
static const char *const control_names[2] = {"from_custom_setting", "global"};

static int control_decode(const char *text, int length)
{
    jsmntok_t tokens[1 + 2 * FM_CUSTOM_SETTINGS];
    struct x70_json json;
    int next[FM_CUSTOM_SETTINGS], keys = 0;
    unsigned int id;
    if (x70_json_parse(&json, text, length, tokens, (int)(sizeof tokens / sizeof tokens[0])) ||
        tokens[0].type != JSMN_OBJECT) return -22;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        int found;
        next[id] = fm_custom_setting_formats[id].global;
        found = x70_json_enum(&json, fm_custom_setting_formats[id].id, control_names, 2, &next[id]);
        if (found < 0) return -22;
        keys += found;
    }
    if (keys != tokens[0].size) return -22;
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) FM_CustomSetting_global[id] = next[id];
    control_ready = 1;
    return 1;
}

static int control_encode(struct x70_json_writer *writer)
{
    unsigned int id;
    int first = 1;
    x70_json_text(writer, "{");
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        int global = FM_CustomSetting_global[id] != 0;
        if (global == fm_custom_setting_formats[id].global) continue;
        FM_JsonWriteStringMember(writer, fm_custom_setting_formats[id].id, control_names[global], &first);
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file FM_CustomSetting_controlSettings =
    X70_SETTINGS_SECTION("setting_control", control_decode, control_encode,
                         control_buffer, sizeof control_buffer, 0);

#if FM_SETTINGS_ARE_STORED
static void control_boot(void)
{
    control_defaults();
    x70_settings_start(&FM_CustomSetting_controlSettings, 300);
}
FM_ON(FM_BootScreenOn, control_boot);
#endif

X70_TOOL_ENTRY(FM_CustomSetting_current);
X70_TOOL_ENTRY(FM_CustomSetting_apply);
