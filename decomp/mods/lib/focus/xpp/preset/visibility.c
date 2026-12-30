/* Render-task policy using native shooting inputs and the stock MF-scale result. */
#include "x70mod.h"
#include "../../include/fm_focus_preset.h"
#include "ui_state.h"

extern volatile unsigned char ui_mode, input_focus_mode, input_display_mode;
extern volatile unsigned short ui_c_rec_state;
extern volatile unsigned int * volatile osd_record_state;
extern int x70_menu_rec_without_active_menu(void);
#ifdef XPP_SNAP_VISIBILITY_OUTPUT_OFFSET
extern volatile unsigned char osd_output_format;
extern volatile unsigned char * volatile osd_visibility_snapshot;
#endif

/* 0 is unknown, 1 is hidden and 2 is shown. Stock rendering publishes this
 * from osd_element_shown(3) after its effective-setting read has released the
 * settings-bank lock. The Snap overlay pass runs afterward. */
X70_SHARED volatile unsigned int FM_FocusXpp_mfElementVisibility;

void FM_FocusXpp_visibilityPublishResult(unsigned int element, unsigned int shown)
{
    unsigned int value = shown ? 2u : 1u;
    if (element != 3) return;
#ifdef XPP_SNAP_VISIBILITY_OUTPUT_OFFSET
    /* The native getter uses the processed snapshot, which can lag the live
     * output during VIEW MODE changes. */
    volatile unsigned char *snapshot = osd_visibility_snapshot;
    value = snapshot ? value | ((unsigned int)snapshot[XPP_SNAP_VISIBILITY_OUTPUT_OFFSET] << 8) : 0u;
#endif
    __atomic_store_n(&FM_FocusXpp_mfElementVisibility, value, __ATOMIC_RELEASE);
}

static int visible_context(volatile unsigned int *record)
{
    unsigned int state, display;
    if (ui_mode != 3 || input_focus_mode != 0) return 0;
    display = input_display_mode;
    if (display != 0 && display != 8) return 0;
    state = ui_c_rec_state;
    if (!snap_rec_is_idle(state)) return 0;
    return x70_menu_rec_without_active_menu() && record &&
        osd_record_state == record && (*record & 3) == 0;
}

int FM_FocusXpp_mfElementShown(void)
{
    /* Native element3 is MF_RANGEFINDER. Use the result already produced by
     * stock rendering; its effective-setting getter takes a settings-bank
     * lock and must not run again from this hot overlay callback. */
    unsigned int value = __atomic_load_n(&FM_FocusXpp_mfElementVisibility, __ATOMIC_ACQUIRE);
#ifdef XPP_SNAP_VISIBILITY_OUTPUT_OFFSET
    if (value && (value >> 8) != osd_output_format) {
        (void)__atomic_compare_exchange_n(&FM_FocusXpp_mfElementVisibility, &value, 0,
                                           0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        return 0;
    }
    value &= 0xffu;
#endif
    return value == 2;
}

int FM_FocusPreset_overlayVisible(void)
{
    volatile unsigned int *record;
    if (ui_mode != 3) return 0;
    record = osd_record_state;
    if (!visible_context(record)) return 0;
    return FM_FocusXpp_mfElementShown() && visible_context(record);
}
