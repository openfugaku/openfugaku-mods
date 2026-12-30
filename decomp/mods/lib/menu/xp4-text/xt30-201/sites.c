/* X-T30 2.01 id guard sites: the X-T3 5.11's sites by X-T3 name, located on the X-T30 by its
 * reviewed shape (decomp/mods/targets/xt30-201.json). The X-T30's line count of any word answers in
 * another tail (cmp r0,#0xfe000000; movne r0,#0; moveq r0,#1), not the X-T3's cmpne pair, so that
 * site keeps the dynamic-id guard and a mod text there is one line. */
#include "../include/xp4_text_guards.h"

ID_GUARD(uilib_text_object_id_guard, r7);
ID_GUARD(uilib_text_lines_id_guard, sl);
/* Both sites load the message ID into r2 from [fp, #8]. r3 holds 0x1059. */
ID_GUARD(uilib_text_create_id_guard, r2);
ID_GUARD(uilib_text_box_id_guard, r2);
ID_GUARD(uilib_text_is_id_33b11b4, r4);
ID_GUARD(uilib_text_is_id_33b1508, r4);
ID_GUARD_LS(uilib_text_is_id_33b1508_again, r4);
ID_GUARD(uilib_text_is_id_33b1d08, r0);
ID_GUARD(uilib_text_is_id_33b32d8, r4);
ID_GUARD(uilib_text_is_id_33b3a30, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_33b1214, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_33b2d98, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_33b3538, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_33b3dc4, r4);
ID_GUARD_BRANCH(uilib_text_id_bound_33d2978, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_33d2cac, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_36cb0ac, r0);
ID_GUARD_BRANCH(uilib_text_id_bound_36d0da8, r5);
ID_GUARD_BRANCH(uilib_text_id_bound_36d0ed8, r5);
DYNAMIC_GUARD(uilib_text_scale_dynamic);
DYNAMIC_GUARD(uilib_text_lines_dynamic);
