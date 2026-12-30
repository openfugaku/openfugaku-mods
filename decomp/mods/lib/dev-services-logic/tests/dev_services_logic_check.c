#include <assert.h>
#include <string.h>
#include "fm_dev_services_logic.h"

static struct FM_DevMailbox box = FM_DEV_MAILBOX_INIT;
static struct FM_DevGuard guard;

static void reset(void)
{
    struct FM_DevMailbox fresh = FM_DEV_MAILBOX_INIT;
    box = fresh;
    guard.stage2_left = 0;
}

static void layout(void)
{
    assert(sizeof box == 4 * FM_DEV_MAILBOX_WORDS);
    assert(box.magic == 0x56535644u && box.version == 3 && box.wake_seconds == 2);
    assert(!memcmp(&box.magic, "DVSV", 4));
    assert((uintptr_t)&box.hook_magic - (uintptr_t)&box == 0x28);
    assert((uintptr_t)&box.spare - (uintptr_t)&box == 0x54);
}

static void guard_runs_once(void)
{
    int i;
    reset();
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE);          /* off */
    box.seconds = 3;
    box.state = FM_DEV_ST_ARMED;
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE && box.seconds == 2);
    box.seconds = 3;                                                     /* the host refreshes the countdown */
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE && box.seconds == 2);
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE && box.seconds == 1);
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_POST && box.seconds == 0);
    assert(box.state == FM_DEV_ST_ARMED && box.fire_stage == 0);         /* nothing latched until the request is ready */
    FM_devGuardPosted(&box, &guard);
    assert(box.state == FM_DEV_ST_FIRING && box.fire_stage == 1 && guard.stage2_left == 10);
    box.state = FM_DEV_ST_ARMED;                                         /* a re-arm after the request must not fire again */
    box.seconds = 1;
    for (i = 0; i < 9; i++)
        assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE);
    assert(box.seconds == 1 && box.fire_stage == 1);
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_DIRECT && box.fire_stage == 2);   /* the 10th tick: stage 2 */
    for (i = 0; i < 20; i++)
        assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE);       /* never again */
}

static void guard_refuses_a_bad_delay(void)
{
    reset();
    box.seconds = 1;
    box.state = FM_DEV_ST_ARMED;
    box.wake_seconds = 0;
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE);
    assert(box.state == FM_DEV_ST_FAILED && box.last_error == FM_DEV_ERR_DEADLINE && box.fire_stage == 0);
    reset();
    box.seconds = 1;
    box.state = FM_DEV_ST_ARMED;
    box.wake_seconds = 0x10000u;
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_NONE && box.state == FM_DEV_ST_FAILED);
    reset();
    box.seconds = 1;
    box.state = FM_DEV_ST_ARMED;
    box.wake_seconds = 0xFFFFu;
    assert(FM_devGuardTick(&box, &guard) == FM_DEV_GUARD_POST);
}

static void apo_hold(void)
{
    reset();
    assert(!FM_devApoHold(&box, 5, 5) && box.boot_stage == 0);
    assert(FM_devApoHold(&box, 0, 5) && box.boot_stage == (FM_DEV_BS_APO_OFF | 1u << 8));
    assert(FM_devApoHold(&box, 3, 3) && box.boot_stage == (FM_DEV_BS_APO_OFF | 1u << 8));   /* the first value stays */
    reset();
    assert(FM_devApoHold(&box, 5, 2) && box.boot_stage == 0);             /* only the source was low: nothing recorded */
}

static void allow_list(void)
{
    static const uint32_t ids[] = {0x42E, 0x443, 0x456, 0x458, 0x450, 0x452, 0x3BF, 0x0D0, 0x0D1, 0x0D3, 0x0D4, 0x3BD, 0x4EE};
    unsigned i;
    for (i = 0; i < sizeof ids / sizeof ids[0]; i++)
        assert(FM_devSettingAllowed(ids[i]));
    assert(!FM_devSettingAllowed(0) && !FM_devSettingAllowed(0x3CE) && !FM_devSettingAllowed(FM_DEV_SAVE_REQUEST));
}

int main(void)
{
    layout();
    guard_runs_once();
    guard_refuses_a_bad_delay();
    apo_hold();
    allow_list();
    return 0;
}
