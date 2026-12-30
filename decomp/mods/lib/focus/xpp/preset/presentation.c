/* Reuse the native auxiliary-text store and its redraw request. */
#include "../../include/fm_focus_preset.h"

extern volatile unsigned char ui_mode;
extern volatile unsigned char overlay_aux_text_state[];
extern unsigned int dispatch_current_task(void);
extern void overlay_set_aux_text(char *text, unsigned int column, unsigned char row,
    unsigned char foreground, unsigned char background);
extern void ui_request_aux_redraw(unsigned int policy);

static int presentation_owner(void)
{
    return ui_mode == 3 && dispatch_current_task() == 1;
}

void FM_FocusPreset_redraw(void)
{
    if (presentation_owner()) ui_request_aux_redraw(2);
}

void FM_FocusPreset_text(char *text, int column, int row, int clear)
{
    if (!presentation_owner() || !text || column < 1 || column > 64 ||
        row < 1 || row > 10 || overlay_aux_text_state[0] > 20) return;
    /* Stock owns clipping, slot replacement, glyph conversion and the redraw.
     * Its suppressed flag and full-store refusal remain native decisions. */
    overlay_set_aux_text(text, (unsigned int)column, (unsigned char)row,
        clear ? 0xff : 0, clear ? 0xff : 8);
}
