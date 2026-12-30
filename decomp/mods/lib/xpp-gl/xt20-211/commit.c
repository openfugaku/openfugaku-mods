/* The stock event-2 commit runs in interrupt context. */
#pragma GCC target("general-regs-only")
#include "../window.h"
#include "fm_hook.h"

extern const volatile unsigned int report_lcd_output_registers[];
/* The kernel writer lies outside the mod region's direct branch range. */
extern __attribute__((long_call)) void xpp_display_write_word(
    const volatile unsigned int *, unsigned int);

void FM_xt20_display_commit_word_aligned(const volatile unsigned int *destination, unsigned int value);
__attribute__((used, noinline))
void FM_xt20_display_commit_word_aligned(const volatile unsigned int *destination, unsigned int value)
{
    const unsigned int offset = (unsigned int)destination - (unsigned int)report_lcd_output_registers;
    xpp_display_write_word(destination, FM_xpp_window_stock_word(offset, value));
}
FM_ALIGNED_CALLBACK(FM_xt20_display_commit_word, FM_xt20_display_commit_word_aligned)

extern void xt20_display_commit_control_call(void);
extern void xt20_display_commit_opacity_call(void);
extern void xt20_display_commit_origin_call(void);
extern void xt20_display_commit_extent_call(void);
extern void xt20_display_commit_base_call(void);
extern void xt20_display_commit_row_skip_call(void);

FM_HOOK_BL_SITE(xt20_display_commit_control_call, FM_xt20_display_commit_word);
FM_HOOK_BL_SITE(xt20_display_commit_opacity_call, FM_xt20_display_commit_word);
FM_HOOK_BL_SITE(xt20_display_commit_origin_call, FM_xt20_display_commit_word);
FM_HOOK_BL_SITE(xt20_display_commit_extent_call, FM_xt20_display_commit_word);
FM_HOOK_BL_SITE(xt20_display_commit_base_call, FM_xt20_display_commit_word);
FM_HOOK_BL_SITE(xt20_display_commit_row_skip_call, FM_xt20_display_commit_word);
