/* X-Processor 5 subject search box.
 *
 * af_group_select_target takes the subject nearest the AF area only if a part of it has its
 * center inside a search box: the AF area scaled by two configuration bytes, in tenths (255
 * searches the whole frame). Zone AF and single point AF read those bytes on three paths, and
 * each ends in a branch to af_search_box_join. The hooks replace those branches; the
 * configuration is never written. */
#include <stdint.h>

#include "x70mod.h"
#include "../../include/fm_focus_search_box.h"
#include "af_box_priority.h"
#include "fm_payload_hooks.h"

extern const char af_search_box_zone_site;
extern const char af_search_box_sized_zone_site;
extern const char af_search_box_point_site;
extern void FM_FocusSearchBoxXp5_entry(void);
uint32_t FM_FocusSearchBoxXp5_scale(uint32_t area_mode, uint32_t stock_scale);

/* 0 leaves stock's scales. Every mod that uses lib/focus links these hooks, so they do nothing
 * until a feature starts them. */
volatile uint32_t FM_FocusSearchBoxXp5_enabled;

uint32_t FM_FocusSearchBoxXp5_scale(uint32_t area_mode, uint32_t stock_scale)
{
    return FM_AfBoxPriority_searchScale(FM_FocusSearchBoxXp5_enabled, area_mode, stock_scale);
}

FM_HOOK_B((uintptr_t)&af_search_box_zone_site, FM_FocusSearchBoxXp5_entry);
FM_HOOK_B((uintptr_t)&af_search_box_sized_zone_site, FM_FocusSearchBoxXp5_entry);
FM_HOOK_B((uintptr_t)&af_search_box_point_site, FM_FocusSearchBoxXp5_entry);

int FM_FocusSearchBox_start(void)
{
    FM_FocusSearchBoxXp5_enabled = 1u;
    (void)FM_PayloadHooks_install(); /* fm_payload_hooks_result holds the outcome */
    return 0;
}
