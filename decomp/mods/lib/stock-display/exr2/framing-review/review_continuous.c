/* IMAGE DISP. CONTINUOUS reviews the photo on UILIB_SUB_SCR_RECSECPREV and its
 * viewfinder scene, which stock draws from routines of their own. The timed
 * reviews (POSTVIEW) are in ../framing-callers/review.c. */
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"

FM_HOOK_CALL(ov48b_selection_variants_draw_variant3, update_descriptor_pair_01a49490, 1,
             FM_Exr2Framing_reviewCompact);
FM_HOOK_CALL(ov48b_selection_variants_draw_variant4, update_descriptor_pair_01a4a9d0, 1,
             FM_Exr2Framing_reviewWide);
