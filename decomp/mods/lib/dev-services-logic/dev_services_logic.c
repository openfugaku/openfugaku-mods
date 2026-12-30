#include "fm_dev_services_logic.h"

void FM_devFail(volatile struct FM_DevMailbox *m, int32_t err)
{
    m->last_error = err;
    m->state = FM_DEV_ST_FAILED;
}

enum FM_DevGuardAction FM_devGuardTick(volatile struct FM_DevMailbox *m, struct FM_DevGuard *guard)
{
    if (m->fire_stage != 0) {
        /* Firing is latched whatever the host writes to state. Stage 2: the controller had stage2_left ticks to
         * run the power-off from the request; if we are still here it is stuck. */
        if (m->fire_stage == 1 && guard->stage2_left && --guard->stage2_left == 0) {
            m->fire_stage = 2;
            return FM_DEV_GUARD_DIRECT;
        }
        return FM_DEV_GUARD_NONE;
    }
    if (m->state != FM_DEV_ST_ARMED || m->seconds == 0)
        return FM_DEV_GUARD_NONE;
    m->seconds = m->seconds - 1;
    if (m->seconds != 0)
        return FM_DEV_GUARD_NONE;
    if (m->wake_seconds == 0 || m->wake_seconds > 0xFFFFu) {
        FM_devFail(m, FM_DEV_ERR_DEADLINE);
        return FM_DEV_GUARD_NONE;
    }
    return FM_DEV_GUARD_POST;
}

void FM_devGuardPosted(volatile struct FM_DevMailbox *m, struct FM_DevGuard *guard)
{
    m->state = FM_DEV_ST_FIRING;
    m->fire_stage = 1;
    guard->stage2_left = FM_DEV_STAGE2_TICKS;
}

int FM_devApoHold(volatile struct FM_DevMailbox *m, uint8_t live, uint8_t source)
{
    if (live >= FM_DEV_APO_OFF_VALUE && source >= FM_DEV_APO_OFF_VALUE)
        return 0;
    if (!(m->boot_stage & FM_DEV_BS_APO_OFF) && live < FM_DEV_APO_OFF_VALUE)    /* first write: remember what the menu had */
        m->boot_stage |= FM_DEV_BS_APO_OFF | (uint32_t)(live + 1) << 8;
    return 1;
}

int FM_devSettingAllowed(uint32_t id)
{
    switch (id) {
    case 0x42E: case 0x443: case 0x456: case 0x458: case 0x450: case 0x452: case 0x3BF:   /* film sim, DR, highlight, shadow, color, sharpness, clarity */
    case 0x0D0: case 0x0D1: case 0x0D3: case 0x0D4: case 0x3BD: case 0x4EE:               /* grain (2), color chrome (2), NR, ISO */
        return 1;
    }
    return 0;
}
