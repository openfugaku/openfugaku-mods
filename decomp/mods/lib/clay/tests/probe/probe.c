#include "fm_event.h"
#include "x70mod.h"
#include "layout.h"

/* A list page laid out by Clay with fixed-advance text, for routine tests. */
X70_SHARED unsigned char clay_probe_arena[512 * 1024] __attribute__((aligned(8)));
X70_SHARED Clay_RenderCommandArray clay_probe_commands;

int clay_probe_layout_run(void)
{
    clay_probe_commands = clay_probe_layout(clay_probe_arena, sizeof clay_probe_arena);
    return clay_probe_commands.length;
}
/* Command layout for the test, from this compiler's ABI. */
X70_SHARED volatile unsigned int clay_probe_command_layout[3] = {
    sizeof(Clay_RenderCommand), __builtin_offsetof(Clay_RenderCommand, commandType),
    __builtin_offsetof(Clay_RenderCommandArray, internalArray),
};
X70_SHARED int (*volatile clay_probe_entries[1])(void);
static void clay_probe_init(void)
{
    (void)clay_probe_command_layout[0];
    clay_probe_entries[0] = clay_probe_layout_run;
}
FM_ON(FM_BootSettings, clay_probe_init);
