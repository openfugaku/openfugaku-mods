/* X-T3 5.11 stock keys for the SHUTTER and MOVIE REC actions
 * (stock_keys.h).
 * - S1 7 and S2 8 (control-ids.generated.json; debug key table 0x223bc9c): the REC key
 *   router (0x1b762b8) feeds REC state machine 70 S1 press/release as inputs 0x0c/0x0d
 *   and S2 as 0x12/0x13; repeats are ignored. The debug shell's `key S1 on`, a hold,
 *   `key S2 on` and both off over ui_post_message took one still on the camera
 *   (2026-11-26).
 * - MOVIE_REC 44: the router acts on the press only (0x1b76cfc: flags 0 -> input 0x27),
 *   the event the MOVIE REC action posts.
 *   In movie mode S2 starts and stops a movie, as stock's router decides. */
#include "../stock_keys.h"

const struct bindings_stock_keys bindings_stock_keys = {
    .half_press = 7, .full_press = 8, .movie_rec = 44,
};
