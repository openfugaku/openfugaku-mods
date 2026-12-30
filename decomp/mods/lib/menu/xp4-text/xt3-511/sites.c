/* X-T3 5.11 id guard sites (ids from 0x1140 on are refused by the stock test). */
#include "../include/xp4_text_guards.h"

ID_GUARD(uilib_text_object_id_guard, r7);
ID_GUARD(uilib_text_lines_id_guard, sl);
ID_GUARD(uilib_text_create_id_guard, r3);
ID_GUARD(uilib_text_box_id_guard, r3);
ID_GUARD(uilib_text_is_id_33b11b4, r4);
ID_GUARD(uilib_text_is_id_33b1508, r4);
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
LINES_GUARD(uilib_text_lines_dynamic);
