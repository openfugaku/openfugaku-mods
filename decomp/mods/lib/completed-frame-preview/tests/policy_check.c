#include <assert.h>
#include <stdint.h>

#include "fm_frame_preview_policy.h"

/* F-Log2 Movie standby on the rear LCD, wanted, nothing started. */
static struct FM_FramePreview_View standby(void)
{
    return (struct FM_FramePreview_View){
        .status = FM_FramePreview_IDLE, .wanted = 1, .record_mode = 0x2d, .panel = 0, .profile = 2,
        .geometry_ok = 1, .live_picture = 1, .menu_open = 0, .record_state = 8,
    };
}

int main(void)
{
    struct FM_FramePreview_View v = standby();

    /* Geometry: the emulator's 720 x 404 at pitch 2048 fits a 480-line frame. */
    assert(FM_FramePreview_geometryFits(404u << 16 | 720u, 2048, 480 * 2048));
    assert(!FM_FramePreview_geometryFits(481u << 16 | 720u, 2048, 480 * 2048));
    assert(!FM_FramePreview_geometryFits(404u << 16 | 1025u, 2048, 480 * 2048));
    assert(!FM_FramePreview_geometryFits(404u << 16 | 720u, 2040, 480 * 2048));
    assert(!FM_FramePreview_geometryFits(0, 2048, 480 * 2048));
    /* The GFX100RF's fixed source, 1600 x 900 at pitch 3200, fills its frame. */
    assert(FM_FramePreview_geometryFits(900u << 16 | 1600u, 3200, 900 * 3200));
    assert(!FM_FramePreview_geometryFits(901u << 16 | 1600u, 3200, 900 * 3200));

    /* Starts only in qualified standby while the feature wants it. */
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_START);
    v.wanted = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not wanted: stock stays */
    v = standby(); v.menu_open = 1;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);
    v = standby(); v.record_state = 34;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not while recording */
    v = standby(); v.profile = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not without F-Log2 */
    v = standby(); v.panel = 1;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not on the EVF */
    v = standby(); v.record_mode = 0x21;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not in stills */
    v = standby(); v.live_picture = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* not in playback */
    v = standby(); v.geometry_ok = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);

    /* A retreat before anything started finishes at once. */
    v = standby(); v.stop_requested = 1;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_FINISH);
    assert(FM_FramePreview_afterDrain(&v) == FM_FramePreview_DRAINED);

    /* Running: shows only in standby; recording hides it at the next commit. */
    v = standby(); v.status = FM_FramePreview_RUNNING;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);
    assert(FM_FramePreview_show(&v));
    v.record_state = 34;
    assert(!FM_FramePreview_show(&v));
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* worker idles, frames kept */
    v = standby(); v.status = FM_FramePreview_RUNNING; v.menu_open = 1;
    assert(FM_FramePreview_show(&v));                         /* a menu over the picture keeps it */

    /* The picture load: a counted load hands over the newest frame; one that
       finds the selector gate taken keeps the frame the LCD got last rather
       than flashing one stock picture (giacomodaros, #3423). */
    {
        const uint32_t stock = 0x2a000000u, frame = 0x0a500000u, newer = 0x0a6c0000u;
        uint32_t shown = 0;
        v = standby(); v.status = FM_FramePreview_RUNNING;
        assert(FM_FramePreview_picture(&v, stock, 1, 0, 1, &shown) == stock && shown == 0);
        assert(FM_FramePreview_picture(&v, stock, 1, 0, 0, &shown) == stock);   /* nothing shown yet */
        assert(FM_FramePreview_picture(&v, stock, 1, frame, 1, &shown) == frame && shown == frame);
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == frame);  /* gate busy */
        assert(shown == frame);
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 1, &shown) == newer && shown == newer);
        assert(FM_FramePreview_picture(&v, stock, 0, newer, 0, &shown) == stock);  /* playback's own */
        assert(FM_FramePreview_picture(&v, stock, 0, newer, 1, &shown) == stock && shown == 0);
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == stock);  /* after a stock picture */

        /* OFF gives stock at once, busy gate or not, and forgets the frame. */
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 1, &shown) == newer);
        v.wanted = 0;
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == stock);
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 1, &shown) == stock && shown == 0);
        v.wanted = 1;
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == stock);
        /* Recording and a drain hide it at the next load, busy or not. */
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 1, &shown) == newer);
        v.record_state = 34;
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == stock);
        v = standby(); v.status = FM_FramePreview_DRAINING;
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 0, &shown) == stock);
        assert(FM_FramePreview_picture(&v, stock, 1, newer, 1, &shown) == stock && shown == 0);
    }

    /* Let go drains and may start again; a retreat drains for good. */
    v = standby(); v.status = FM_FramePreview_RUNNING; v.wanted = 0;
    assert(!FM_FramePreview_show(&v));
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    v.status = FM_FramePreview_DRAINING;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    assert(FM_FramePreview_afterDrain(&v) == FM_FramePreview_IDLE);
    v = standby(); v.status = FM_FramePreview_RUNNING; v.stop_requested = 1;
    assert(!FM_FramePreview_show(&v));
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    assert(FM_FramePreview_afterDrain(&v) == FM_FramePreview_DRAINED);
    v.status = FM_FramePreview_DRAINED;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);   /* never restarts after a retreat */
    v.stop_requested = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);

    /* Leaving F-Log2 Movie or the rear LCD frees the memory. */
    v = standby(); v.status = FM_FramePreview_RUNNING; v.record_mode = 0x21;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    v = standby(); v.status = FM_FramePreview_RUNNING; v.panel = 1;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    v = standby(); v.status = FM_FramePreview_RUNNING; v.profile = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);

    /* A failed worker drains into FAULT and stays there. */
    v = standby(); v.status = FM_FramePreview_RUNNING; v.worker_failed = 1;
    assert(!FM_FramePreview_show(&v));
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_DRAIN);
    assert(FM_FramePreview_afterDrain(&v) == FM_FramePreview_FAULT);
    v.status = FM_FramePreview_FAULT; v.worker_failed = 0;
    assert(FM_FramePreview_tickAction(&v) == FM_FramePreview_NOTHING);
    return 0;
}
