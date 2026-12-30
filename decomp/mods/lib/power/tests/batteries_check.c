#include <assert.h>
#include <string.h>

#include "batteries.h"

static const struct FM_PowerXp5_Cache genuine = {
    .attached = {1, 0, 0}, .percent = {90, 0, 0}, .full = {2080, 0, 0},
    .remaining = {1825, 0, 0}, .health = {95, 0, 0}, .ticks = 0xfffffff0u,
};

int main(void)
{
    struct FM_PowerBatteries value;
    memset(&value, 0xff, sizeof value);
    FM_PowerXp5_decode(&genuine, &value);
    assert(value.slot[FM_POWER_SLOT_BODY].present && value.slot[FM_POWER_SLOT_BODY].percent == 90);
    assert(value.slot[FM_POWER_SLOT_BODY].fullMah == 2080 && value.slot[FM_POWER_SLOT_BODY].remainingMah == 1825);
    assert(value.slot[FM_POWER_SLOT_BODY].healthPercent == 95);
    assert(!value.slot[FM_POWER_SLOT_GRIP_LEFT].present && !value.slot[FM_POWER_SLOT_GRIP_RIGHT].present);
    assert(!value.usbPower && value.ticks10ms == 0xfffffff0u);

    /* Stock's slot 1 is the right grip battery and slot 2 the left one. */
    struct FM_PowerXp5_Cache grip = genuine;
    grip.attached[1] = grip.attached[2] = 1;
    grip.full[1] = 1111;
    grip.full[2] = 2222;
    grip.percent[1] = 255;
    FM_PowerXp5_decode(&grip, &value);
    assert(value.slot[FM_POWER_SLOT_GRIP_RIGHT].fullMah == 1111 && value.slot[FM_POWER_SLOT_GRIP_LEFT].fullMah == 2222);
    assert(value.slot[FM_POWER_SLOT_GRIP_RIGHT].percent == 100);

    /* A grip alone is not USB power. */
    assert(!value.usbPower);
    grip.usbPower = 1;
    FM_PowerXp5_decode(&grip, &value);
    assert(value.usbPower);

    struct FM_PowerXp5_Shared shared = {0};
    struct FM_PowerBatteries out;
    assert(FM_PowerXp5_read(&shared, &out) == -11);
    FM_PowerXp5_write(&shared, &value);
    assert(FM_PowerXp5_read(&shared, &out) == 0 && !memcmp(&out, &value, sizeof out));
    shared.sequence |= 1u; /* a writer that has not finished */
    assert(FM_PowerXp5_read(&shared, &out) == -11);
    shared.sequence = 0xfffffffeu; /* the count wraps past the "no value yet" 0 */
    FM_PowerXp5_write(&shared, &value);
    assert(shared.sequence == 2u && FM_PowerXp5_read(&shared, &out) == 0);
    return 0;
}
