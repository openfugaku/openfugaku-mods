#ifdef A7_CARD_TARGET
/* The A7 loader walks the file entries directly. */
#define FM_EVENT_SUBSCRIBE_(event, record) _Static_assert(0, "unexpected " #event " subscriber");
#endif
#include "x70_settings.h"

#include <assert.h>
#include <string.h>

static char early_buffer[32], ready_buffer[64];
FM_NATIVE_SETTINGS_SECTION(early, EARLY_SAFE, "before", 0, 0, early_buffer, sizeof early_buffer, 0);
FM_NATIVE_SETTINGS_SECTION(ready, WHEN_READY, "screen.value", 0, 0, ready_buffer, sizeof ready_buffer, 0);

#ifdef A7_CARD_TARGET
int main(void)
{
    assert(xpp_settings_entry_early == &early);
    assert(xpp_settings_entry_ready == &ready);
    return 0;
}
#else
static unsigned int calls;

int x70_settings_register(struct x70_settings_file *file, int period)
{
    assert(file == &early && period == 300 && calls == 0);
    ++calls;
    return 0;
}

int x70_settings_start(struct x70_settings_file *file, int period)
{
    assert(file == &ready && period == 300 && calls == 1);
    ++calls;
    return 0;
}

int main(void)
{
    const FM_Subscriber *settings = &fm_on_FM_BootSettings_early_register;
    const FM_Subscriber *screen = &fm_on_FM_BootScreenOn_ready_start;
    assert(settings->startup == FM_BootSettings_startup);
    assert(screen->startup == FM_BootScreenOn_startup);
    assert(strcmp(settings->name, "before") == 0);
    assert(strcmp(screen->name, "screen.value") == 0);
    settings->handler();
    assert(calls == 1);
    screen->handler();
    assert(calls == 2);
    return 0;
}
#endif
