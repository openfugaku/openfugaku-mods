/* Stock controller notifications for the opt-in Q/Fn receiver.
 * Original snapshot/restore routines retain their complete image copies. */
#include "api.h"
#include "x70mod.h"
#include "x70_qfn.h"
#include "ui/record/frame_policy.h"
#include "qfn_native_target.h"
_Static_assert(QFN_NATIVE_FRAME_ACTION_OFFSET % sizeof(int) == 0, "Native Q/Fn action alignment");
#if X70_MENU_NODE_BYTES == 0x24
_Static_assert(__builtin_offsetof(struct shared_frame_policy, mode_0) ==
    QFN_NATIVE_FRAME_ACTION_OFFSET, "X70 Q/Fn action offset");
#endif

void x70_qfn_controller_open(int stage, int menu, int kind, int setting)
{
    ui_restore_menu_setting_context(stage, menu, kind, setting);
    x70_qfn_context(stage, menu, kind, setting, 0);
}
void x70_qfn_controller_close(int stage, int menu, int kind, int setting)
{
    /* Q's generic 0x1f close also carries DISP/BACK (action 9), which must
     * discard. Q (49) and S1 (7) accept without MENU/OK's action 1.
     * Explicit 0x1c/0x1e cancels remain owned by x70_qfn_context. */
#if X70_MENU_NODE_BYTES == 0x2c
    int action = *(volatile int *)((unsigned char *)&frame_policy + QFN_NATIVE_FRAME_ACTION_OFFSET);
#else
    int action = *(volatile int *)&frame_policy.mode_0;
#endif
    int accept = action == 1 || (menu == QFN_NATIVE_Q_SCENE && action != 9);
    ui_restore_menu_setting_context(stage, menu, kind, setting);
    if (x70_qfn_context(stage, menu, kind, setting, accept))
        ui_input_swap_state(0);
}
void x70_qfn_controller_snapshot(int action, int setting)
{
    x70_qfn_snapshot(action, setting);
    ui_update_setting_value_snapshot(action, setting);
}
FM_HOOK_CALL(ui_dispatch_menu_cursor_and_save_event, ui_restore_menu_setting_context, 1, x70_qfn_controller_close);
FM_HOOK_CALL(ui_dispatch_menu_cursor_and_save_event, ui_restore_menu_setting_context, 2, x70_qfn_controller_open);
/* This existing stock call remains usable when a consumer overrides the
 * handler's public symbol. The linker alias resolves the original routine,
 * and the builder verifies its original BL word at the same read boundary. */
void x70_qfn_stock_profile_mode(int operation);
X70MOD_RECORD(X70MOD_KIND_BL,(unsigned int)&x70_qfn_stock_profile_mode+0x40,&x70_qfn_controller_snapshot,0xebfffa71,"x70_qfn_controller_snapshot");
