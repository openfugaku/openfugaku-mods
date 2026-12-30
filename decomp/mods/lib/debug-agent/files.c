#include "files.h"

#include "agent.h"
#include "fm_debug_platform.h"

#define WAIT_TICKS (2u * FM_DEBUG_TICKS_PER_SECOND)
#define LOOK_MS 10u

static uint32_t under_way, powering_off;

static void end(void)
{
    __atomic_sub_fetch(&under_way, 1u, __ATOMIC_SEQ_CST);
}

/* Counted before the look: either this sees the power-off, or that sees this. */
static int begin(void)
{
    __atomic_add_fetch(&under_way, 1u, __ATOMIC_SEQ_CST);
    if (!FM_DebugFiles_poweringOff())
        return 1;
    end();
    return 0;
}

int FM_DebugFiles_write(const char *path, const void *buffer, uint32_t bytes)
{
    int status = FM_DEBUG_FILE_ERROR;
    if (begin()) {
        status = FM_DebugPlatform_fileWrite(path, buffer, bytes);
        end();
    }
    return status;
}

int FM_DebugFiles_delete(const char *path)
{
    int status = FM_DEBUG_FILE_ERROR;
    if (begin()) {
        status = FM_DebugPlatform_fileDelete(path);
        end();
    }
    return status;
}

void FM_DebugFiles_powerOff(void)
{
    const uint32_t begun = FM_DebugPlatform_ticks();

    FM_DebugShared_set(&powering_off, 1);
    /* A sleep takes a tick or more longer than asked. The looks only bound a clock that stands still. */
    for (uint32_t looks = 0; FM_DebugShared_get(&under_way) && looks < WAIT_TICKS &&
                             FM_DebugPlatform_ticks() - begun < WAIT_TICKS; ++looks)
        FM_DebugPlatform_sleep(LOOK_MS);
}

int FM_DebugFiles_poweringOff(void)
{
    return FM_DebugShared_get(&powering_off) != 0;
}
