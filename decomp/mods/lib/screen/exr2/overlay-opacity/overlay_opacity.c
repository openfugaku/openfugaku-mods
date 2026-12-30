#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "fm_native_state.h"
#include "x70_menu.h"
#include "overlay_opacity_abi.generated.h"
#include "drivers/display/output_configuration_state.h"
#include "../../include/fm_display_engine.h"
#include "drivers/display/display_state.h"
#include "../../include/x70_compositor.h"
#include "../../include/fm_screen_overlay_opacity.h"

_Static_assert(sizeof(display_saved_bank.contexts[0]) == OVERLAY_OPACITY_ABI_DISPLAY_SAVED_CONTEXT_STRIDE,
               "Opacity saved context stride");
_Static_assert(OVERLAY_OPACITY_ABI_DISPLAY_SAVED_RANGE_ALPHA_BASE_OFFSET + 4 <=
               OVERLAY_OPACITY_ABI_DISPLAY_SAVED_CONTEXT_STRIDE,
               "Opacity saved range-alpha slots fit the selected context");
_Static_assert(__builtin_offsetof(__typeof__(display_saved_bank), contexts[0].primary_flags) ==
               OVERLAY_OPACITY_ABI_DISPLAY_SAVED_PRIMARY_FLAGS_OFFSET, "Opacity primary flags offset");
_Static_assert(__builtin_offsetof(__typeof__(menu_cursor), active_1368) ==
               OVERLAY_OPACITY_ABI_MENU_CURSOR_ACTIVE_OFFSET, "Opacity menu active offset");
_Static_assert(__builtin_offsetof(__typeof__(display_configuration_selection), bridge_mode) ==
               OVERLAY_OPACITY_ABI_DISPLAY_SELECTED_BRIDGE_MODE_OFFSET, "Opacity bridge mode offset");
_Static_assert(__builtin_offsetof(__typeof__(display_configuration_selection), primary_source) ==
               OVERLAY_OPACITY_ABI_DISPLAY_SELECTED_PRIMARY_SOURCE_OFFSET, "Opacity primary source offset");

static int recording(void)
{
    return FM_NativeState_mode() == (int)OVERLAY_OPACITY_ABI_REC_MODE_VALUE;
}

int FM_Screen_opacityPrepareStatus = -1;
X70_SHARED static volatile unsigned int unscaled_stock_alpha[2];

static unsigned int percent_now(unsigned int engine)
{
    if (engine >= 2) return 100;
    if (READ(menu_cursor.active_1368)) {
        if (recording() &&
            (READ(display_saved_bank.contexts[engine].primary_flags) &
             OVERLAY_OPACITY_ABI_DISPLAY_SAVED_PRIMARY_FLAGS_MASK))
            return FM_Screen_menuOpacity();
    } else if (recording()) return FM_Screen_indicatorOpacity();
    return 100;
}

static void prepare_stock_commit(unsigned int engine, unsigned int stock_window)
{
    unsigned int saved_alpha, percent;
    volatile unsigned char *saved;
    if (engine >= 2 || (stock_window != 0 && stock_window != 3)) return;
    if (!READ(display_runtime_bank.contexts[engine].initialized) ||
        (unsigned int)FM_DisplayEngine_selected() != engine) return;
    saved_alpha = READ(unscaled_stock_alpha[engine]);
    if (saved_alpha == 0 || saved_alpha > 256) return;
    percent = percent_now(engine);
    if (percent > 100) return;
    saved = (volatile unsigned char *)&display_saved_bank.contexts[engine];
    saved[OVERLAY_OPACITY_ABI_DISPLAY_SAVED_RANGE_ALPHA_BASE_OFFSET + stock_window] =
        (unsigned char)(((saved_alpha - 1) * percent + 50) / 100);
}

void FM_Screen_registerOpacityPrepare(void)
{
    FM_Screen_opacityPrepareStatus =
        x70_compositor_register_stock_prepare(prepare_stock_commit);
}

FM_ON(FM_BootScreenOn, FM_Screen_registerOpacityPrepare);

/* Stock rebuilds the OSD's range on every presentation. Modify its window
 * alpha, leaving source pixels, geometry, format and the live-video plane
 * alone. The call hook is inside configure_display, so screen-cache's outer
 * configuration hooks retain the same opacity when they move stock's OSD.
 * Exclusive compositor sessions do not execute this stock configuration. */
void FM_Screen_writeBlendedRange(int group, unsigned int item, const unsigned short *values)
{
    unsigned short packet[OVERLAY_OPACITY_ABI_RANGE_PACKET_SIZE / sizeof(unsigned short)];
    unsigned int i, percent;
    int engine = FM_DisplayEngine_selected();
    percent = percent_now((unsigned int)engine);
    if (group == 1 && item == 0 && engine >= 0 && engine < 2) {
        unscaled_stock_alpha[engine] =
            ((const unsigned char *)values)[OVERLAY_OPACITY_ABI_RANGE_ALPHA_BYTE] + 1;
        __asm__ volatile("dmb sy" ::: "memory");
    }
    for (i = 0; i < sizeof(packet) / sizeof(packet[0]); i++) packet[i] = values[i];
    if (group == 1 && item == 0)
        ((unsigned char *)packet)[OVERLAY_OPACITY_ABI_RANGE_ALPHA_BYTE] = (((const unsigned char *)values)[OVERLAY_OPACITY_ABI_RANGE_ALPHA_BYTE] * percent + 50) / 100;
    display_write_selected_range(group, item, packet);
}
FM_HOOK_CALL(vglib_configure_display, display_write_selected_range, 1, FM_Screen_writeBlendedRange);
