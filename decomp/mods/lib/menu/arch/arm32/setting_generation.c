/* A generation count of stock setting applications, advanced from
 * stock-settings' FM_SettingApplied, which owns the stock call. */
#include "internal.h"
#include "fm_setting_applied.h"

X70_SHARED static volatile unsigned int settings_generation;
X70_SHARED static void (*settings_observers[4])(unsigned int);
X70_SHARED static unsigned int settings_observer_count;

static void settings_record_applied(const struct FM_SettingApplied *applied)
{
    unsigned int generation = __sync_add_and_fetch(&settings_generation, 1);
    unsigned int i, count = settings_observer_count;
    (void)applied;
    for (i = 0; i < count; ++i) settings_observers[i](generation);
}

unsigned int x70_settings_generation(void)
{
    return settings_generation;
}

int x70_settings_generation_observe(void (*observer)(unsigned int generation))
{
    unsigned int i, count = settings_observer_count;
    if (!observer) return -22;
    for (i = 0; i < count; ++i)
        if (settings_observers[i] == observer) return 0;
    if (count >= sizeof settings_observers / sizeof settings_observers[0])
        return -28;
    settings_observers[count] = observer;
    __sync_synchronize();
    settings_observer_count = count + 1;
    return 0;
}
FM_ON(FM_SettingApplied, settings_record_applied);
