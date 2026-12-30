/* The values of a mod's custom setting as records beside each of C1-C7, each
 * under the name of the action that edits it (lib/custom-setting-extras). */
#include "fm_event.h"
#include "fm_custom_setting.h"
#include "fm_custom_extra.h"

struct carried {
    struct FM_CustomExtra extra;
    unsigned int value;                 /* enum fm_custom_value_id */
};
static struct carried carried[FM_CUSTOM_EXTRAS_MAX];
static unsigned int carried_count;

static int live(const struct carried *of, int *values)
{
    return FM_CustomSetting_current(fm_custom_value_formats[of->value].setting, values);
}

static unsigned int place(const struct carried *of)
{
    return of->value - fm_custom_setting_formats[fm_custom_value_formats[of->value].setting].first;
}

static int read_value(const struct FM_CustomExtra *extra)
{
    const struct carried *of = (const struct carried *)extra;
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    return live(of, values) ? values[place(of)] : extra->fallback;
}

static void write_value(const struct FM_CustomExtra *extra, int value)
{
    const struct carried *of = (const struct carried *)extra;
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    if (!live(of, values) || values[place(of)] == value)
        return;
    values[place(of)] = value;
    (void)FM_CustomSetting_apply(fm_custom_value_formats[of->value].setting, values, 1);
}

static void carry(unsigned int id)
{
    const struct FM_CustomSetting *setting = FM_CustomSetting_owner(id);
    const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
    for (unsigned int i = 0; setting && i < format->count && carried_count < FM_CUSTOM_EXTRAS_MAX; ++i) {
        struct carried *of = &carried[carried_count];
        if (!setting->values[i].action)
            continue;
        of->extra = (struct FM_CustomExtra){
            .key = setting->values[i].action, .fallback = fm_custom_value_formats[format->first + i].initial,
            .read = read_value, .write = write_value,
        };
        of->value = format->first + i;
        ++carried_count;
        FM_CustomExtras_register(&of->extra);
    }
}

static void carry_all(void)
{
    for (unsigned int id = 0; id < FM_CUSTOM_SETTINGS; ++id)
        carry(id);
}
FM_ON(FM_BootScreenOn, carry_all);
