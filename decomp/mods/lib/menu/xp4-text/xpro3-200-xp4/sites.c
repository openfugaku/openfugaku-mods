/* X-Pro3 2.00 id guard sites, by X-T3 site name: the X-E4 2.01 shape with the X-Pro3 bound. The
 * X-Pro3 compares the id with a register-held bound (movw r3,#0x1210; cmp rN,r3: ids above 0x1210
 * are refused), so the first displaced word is the compare itself and each guard re-runs it. The
 * create and box guards sit on the load of the id before the compare (ldr r2,[fp,#8]) and test r2.
 * As on the X-E4, three of the X-T3 widget id tests (_33b11b4, _33b32d8, _33b3a30: cmp r4,#0x1140;
 * movhs r3,#0) have no twin: a scan of the UILIB overlay for the bound finds only the sites below
 * and the entry-hooked getters of text.c.
 * Sites: uilib_text_* symbols in decomp/mods/targets/xpro3-200-xp4.json. */
#include "../include/xp4_text_guards.h"

ID_GUARD(uilib_text_object_id_guard, r7);
ID_GUARD(uilib_text_lines_id_guard, sl);
ID_GUARD(uilib_text_create_id_guard, r2);
ID_GUARD(uilib_text_box_id_guard, r2);
ID_GUARD(uilib_text_is_id_xt3_511_33b1508, r4);
ID_GUARD(uilib_text_is_id_xt3_511_33b1d08, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33b1214, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33b2d98, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33b3538, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33b3dc4, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33d2978, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_33d2cac, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_36cb0ac, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_36d0da8, r5);
ID_GUARD_BRANCH(uilib_text_id_bound_xt3_511_36d0ed8, r5);
DYNAMIC_GUARD(uilib_text_scale_dynamic);
LINES_GUARD(uilib_text_lines_dynamic);
