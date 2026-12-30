/* X-S10 3.11 id guard sites. The X-S10 compares the id with a register-held bound as the X-T4 2.12
 * does (movw r3,#0xea4; cmp rN,r3: ids above 0xea4 are refused), and every site has the X-T4's shape:
 * the first displaced word is the compare, then a bhi (ID_GUARD_BRANCH, the create and box guards on
 * the load of the id into r2), a movhi or mvnhi (ID_GUARD), the repeated `cmp r4, r3; cmpls r6, #4`
 * after 33b1508's site (ID_GUARD_LS), and the dynamic-id pair of the measure and the line count.
 * Sites: xp4_sibling_units and xp4_text_sites rows in firmware/x-s10/3.11/facts.json (overlay arena
 * stream-00b40274). */
#include "../include/xp4_text_guards.h"

ID_GUARD(uilib_text_object_id_guard, r7);
ID_GUARD(uilib_text_lines_id_guard, sl);
ID_GUARD_BRANCH(uilib_text_create_id_guard, r2);
ID_GUARD_BRANCH(uilib_text_box_id_guard, r2);
ID_GUARD(uilib_text_is_id_xt3_511_33b11b4, r4);
ID_GUARD(uilib_text_is_id_xt3_511_33b1508, r4);
ID_GUARD_LS(uilib_text_is_id_xt3_511_33b1508_again, r4);
ID_GUARD(uilib_text_is_id_xt3_511_33b1d08, r0);
ID_GUARD(uilib_text_is_id_xt3_511_33b32d8, r4);
ID_GUARD(uilib_text_is_id_xt3_511_33b3a30, r4);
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
