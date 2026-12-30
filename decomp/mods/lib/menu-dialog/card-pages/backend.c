/* Opt-in native RESET presentation; plain menu-dialog retains its ABI. */
const unsigned int x70_dialog_card_backend = 1;

#include "api.h"
#include "x70mod.h"
#include "menu_dialog_target.h"
#include "fm_event_rows.h"
extern int x70_dialog_menu_scene(void);
static void confirmation(void)
{
    if (!x70_dialog_menu_scene()) overlay_render_secondary_message_915();
}
/* Original RESET event 0x1a2's body word, verified from the X70 symbol table. */
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(0x1a2), FM_EVENT_DRAW_SLOT(FUJIMOD_DIALOG_RESET_SCENE),
                 confirmation,overlay_render_secondary_message_915, FM_PHASE_OVERLAYS);
