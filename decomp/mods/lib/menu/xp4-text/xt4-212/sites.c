/* X-T4 2.12 and X-T30 II 2.04 id guard sites. Both compare the id with a register-held bound
 * (movw r3,#0xe47; cmp rN,r3: ids above 0xe47 are refused), so the first displaced word is the
 * compare itself and each guard re-runs it; the guards are the X-T3's, by X-T3 site name.
 * The create and box guards are a compare and a branch here (the X-T3 compares, then loads).
 * The is_id guards fold the bound into a flag (`cmp r4, r2; movhi r3, #0; andls r3, r3, #1`, or
 * `movhi sl, #0; movls sl, #1`): a mod id resumes at the second word with the flags of an id below the
 * bound, as a stock id below it does. After 33b1508's site the X-T4 compares the id again
 * (`cmp r4, r3; cmpls r6, #4; bne`); its `_again` site makes that compare pass a mod id too.
 * The X-T30 II uses 0xe0c and an immediate icon limit in LINES_GUARD. Branch destinations
 * come from each firmware's own xp4_sibling_units and xp4_text_sites rows. */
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
