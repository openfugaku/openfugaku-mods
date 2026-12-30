/* Emulator-only intentional violations. The mod builder supplies addresses. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"

extern int ui_profile_setting_write(int setting, int value, int image, int slot);

unsigned int scoped_fixture_touch(volatile unsigned int *address, unsigned int value)
{
    *address = value;
    return *address;
}

int scoped_fixture_stock_write(unsigned int value)
{
    return ui_profile_setting_write(4, value, 0, 0);
}

/* Keep both controls in the ordinary mod link, without installing any hook. */
X70_SHARED unsigned int scoped_fixture_entries[2];
static void scoped_fixture_init(void)
{
    scoped_fixture_entries[0] = (unsigned int)scoped_fixture_touch;
    scoped_fixture_entries[1] = (unsigned int)scoped_fixture_stock_write;
}
FM_ON(FM_BootSettings, scoped_fixture_init);
