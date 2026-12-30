#include "fm_frame_preview_policy.h"

int FM_FramePreview_geometryFits(uint32_t size_word, uint32_t pitch, uint32_t capacity)
{
    uint32_t width = size_word & 0xffffu, height = size_word >> 16;
    return width >= 16u && height >= 3u && pitch % 16u == 0 && width * 2u <= pitch &&
           (uint64_t)height * pitch <= capacity;
}

int FM_FramePreview_profile(const struct FM_FramePreview_View *view)
{
    return view->record_mode == FM_FRAME_PREVIEW_MOVIE_MODE && view->panel == 0 &&
           (view->profile == 2 || view->profile == 3) && view->geometry_ok;
}

int FM_FramePreview_show(const struct FM_FramePreview_View *view)
{
    return view->status == FM_FramePreview_RUNNING && !view->stop_requested && !view->worker_failed &&
           view->wanted && FM_FramePreview_profile(view) && view->live_picture &&
           view->record_state == FM_FRAME_PREVIEW_RECORD_STANDBY;
}

uint32_t FM_FramePreview_picture(const struct FM_FramePreview_View *view, uint32_t stock,
                                 int stock_live, uint32_t frame, int counted, uint32_t *shown)
{
    if (!counted)
        return *shown && stock_live && FM_FramePreview_show(view) ? *shown : stock;
    uint32_t result = FM_FramePreview_show(view) && stock_live && frame ? frame : stock;
    *shown = result != stock ? result : 0;
    return result;
}

enum FM_FramePreview_Action FM_FramePreview_tickAction(const struct FM_FramePreview_View *view)
{
    switch (view->status) {
    case FM_FramePreview_IDLE:
        if (view->stop_requested)
            return FM_FramePreview_FINISH;
        if (view->wanted && FM_FramePreview_profile(view) && view->live_picture && !view->menu_open &&
            view->record_state == FM_FRAME_PREVIEW_RECORD_STANDBY)
            return FM_FramePreview_START;
        return FM_FramePreview_NOTHING;
    case FM_FramePreview_RUNNING:
        if (view->stop_requested || view->worker_failed || !view->wanted ||
            view->record_mode != FM_FRAME_PREVIEW_MOVIE_MODE || view->panel != 0 ||
            (view->profile != 2 && view->profile != 3))
            return FM_FramePreview_DRAIN;
        return FM_FramePreview_NOTHING;
    case FM_FramePreview_DRAINING:
        return FM_FramePreview_DRAIN;
    default:
        return FM_FramePreview_NOTHING;
    }
}

uint32_t FM_FramePreview_afterDrain(const struct FM_FramePreview_View *view)
{
    if (view->stop_requested)
        return FM_FramePreview_DRAINED;
    return view->worker_failed ? FM_FramePreview_FAULT : FM_FramePreview_IDLE;
}
