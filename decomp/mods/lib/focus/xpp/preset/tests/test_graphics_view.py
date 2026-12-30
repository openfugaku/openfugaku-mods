"""Host checks of XPP view policy with explicit visibility/calibration sinks.

Native bitmap rotation and scale conversion have separate graph/routine checks.
"""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]
ROOT = LIB.parents[2]


def test_view_layout_painter_context_and_stale_input_refusal(tmp_path):
    cc = shutil.which('cc')
    if cc is None:
        pytest.skip('needs host C compiler')
    shim = tmp_path / 'shim.h'
    shim.write_text('#define X70MOD_H\n#define X70_SHARED\n#define READ(v) (*(volatile __typeof__(v) *)&(v))\n')
    source = tmp_path / 'view.c'
    source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "fm_focus_preset_view.h"
#include "fm_focus_preset.h"
#include "readback_hooks.h"
#include "hyperfocal.h"
#include "xpp_osd_image.h"
enum { SNAPSHOT_BYTES = XPP_OSD_SNAPSHOT_ORIENTATION + sizeof(unsigned short) };
volatile unsigned char osd_output_format;
static volatile unsigned char snapshot[SNAPSHOT_BYTES], replacement[SNAPSHOT_BYTES];
volatile unsigned char * volatile osd_lens_execution_snapshot = snapshot;
unsigned int snap_hyperfocal,snap_hyperfocal_once;
static int visible=1, scale_ready=1, frame_ready=1, visibility_calls, frame_calls, scale_calls;
static unsigned int selected_index=50, transition, frame_change;
static int hyperfocal_ready=1, hyperfocal_matches_ready=1;
static unsigned int hyperfocal_target=1500, hyperfocal_snapshot_calls, hyperfocal_matches_calls;
static unsigned int paints;
int FM_FocusPreset_overlayVisible(void) {
    ++visibility_calls;
    if(visibility_calls==2){
        if(transition==1)osd_output_format^=1;
        if(transition==2)*(volatile unsigned short *)(snapshot+XPP_OSD_SNAPSHOT_ORIENTATION)^=2;
        if(transition==3)osd_lens_execution_snapshot=replacement;
        if(transition==4)frame_change=4;
        if(transition==5)snap_hyperfocal_once=0;
        if(transition==6)hyperfocal_target++;
        if(transition==7)hyperfocal_matches_ready=0;
    }
    return visible;
}
int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *out) {
    ++frame_calls;if(!frame_ready)return 0;
    *out=(struct FM_FocusXppFrameSample){.context=1,.serial=frame_calls,
        .frame={.position=frame_calls,.direction=frame_calls%2,.iris=2,.context=25}};
    if(frame_change==4&&frame_calls>=3)out->context++;
    if(frame_calls==2){
        if(frame_change==1)out->context++;
        if(frame_change==2)out->frame.iris++;
        if(frame_change==3)out->frame.context++;
    }
    return 1;
}
int FM_FocusScale_scalarScaleIndex(unsigned int target,unsigned int *out) {
    ++scale_calls;assert(target==1500);if(!scale_ready)return 0;*out=selected_index;return 1;
}
int FM_FocusXpp_hyperfocalSnapshot(struct FM_FocusXppHyperfocalSample *out) {
    ++hyperfocal_snapshot_calls;if(!hyperfocal_ready||!out)return 0;
    *out=(struct FM_FocusXppHyperfocalSample){.frame={.context=1,
        .frame={.iris=2,.context=25}},.target=hyperfocal_target};return 1;
}
int FM_FocusXpp_hyperfocalMatches(const struct FM_FocusXppHyperfocalSample *sample) {
    ++hyperfocal_matches_calls;
    return hyperfocal_matches_ready&&sample&&sample->target==hyperfocal_target;
}
struct ov48b_resource_object *xpp_osd_canvas_image_in_group(unsigned int group,int x,int y,
    const void *pixels,unsigned int w,unsigned int h,unsigned int stride,unsigned int dw,
    unsigned int dh,enum xpp_osd_view_rotation rotation) {
    assert(group==1&&x==7&&y==8&&pixels==snapshot);
    assert(w==3&&h==4&&stride==5&&dw==3&&dh==4);
    assert((unsigned int)rotation==(osd_output_format?90:0));++paints;return 0;
}
static void reset(unsigned int output,unsigned int orientation) {
    osd_output_format=output;osd_lens_execution_snapshot=snapshot;
    *(volatile unsigned short *)(snapshot+XPP_OSD_SNAPSHOT_ORIENTATION)=(unsigned short)orientation;
    visible=scale_ready=frame_ready=1;visibility_calls=frame_calls=scale_calls=0;
    transition=frame_change=0;selected_index=50;
    snap_hyperfocal=snap_hyperfocal_once=0;
    hyperfocal_ready=hyperfocal_matches_ready=1;hyperfocal_target=1500;
    hyperfocal_snapshot_calls=hyperfocal_matches_calls=0;
}
int main(void) {
    struct FM_FocusPresetView view,canary;
    reset(0,0x2001);assert(FM_FocusPreset_graphicsView(&view,1500,1,0));
    assert(view.badge_x==82&&view.badge_y==330&&view.triangle_x==360&&view.triangle_y==430&&view.rotation==0);
    assert(view.context==&view);
    view.image(view.context,7,8,(const void *)snapshot,3,4,5);assert(paints==1);
    reset(1,0);assert(FM_FocusPreset_graphicsView(&view,1500,1,0));
    assert(view.badge_x==112&&view.badge_y==393&&view.triangle_x==320&&view.triangle_y==450&&view.rotation==0);
    for(unsigned int rotation=90;rotation<=270;rotation+=180){
        reset(1,rotation==90?0x2001:0x2003);assert(FM_FocusPreset_graphicsView(&view,1500,1,0));
        assert(view.badge_x==90&&view.badge_y==514&&view.triangle_x==240&&view.triangle_y==572&&view.rotation==rotation);
        if(rotation==90)view.image(view.context,7,8,(const void *)snapshot,3,4,5);
    }
    for(unsigned int output=0;output<2;++output)
    for(unsigned int index=0;index<=100;index+=100){
        reset(output,0);selected_index=index;assert(FM_FocusPreset_graphicsView(&view,1500,1,0));
        assert(view.triangle_x==(output?(index?470:169):(index?560:160)));
    }
    for(unsigned int change=1;change<=3;++change){
        reset(1,0);frame_change=change;assert(FM_FocusPreset_graphicsView(&view,1500,1,0));assert(!view.triangle_x);
    }
    reset(1,0);transition=4;assert(FM_FocusPreset_graphicsView(&view,1500,1,0)&&!view.triangle_x);
    reset(1,0);scale_ready=0;assert(FM_FocusPreset_graphicsView(&view,1500,1,0)&&!view.triangle_x);
    assert(!hyperfocal_snapshot_calls&&!hyperfocal_matches_calls);
    reset(1,0);frame_ready=0;assert(FM_FocusPreset_graphicsView(&view,1500,1,0)&&!view.triangle_x);
    assert(!hyperfocal_snapshot_calls&&!hyperfocal_matches_calls);
    reset(1,0);assert(FM_FocusPreset_graphicsView(&view,0,0,0)&&!view.triangle_x&&!frame_calls&&!scale_calls);
    reset(1,0);snap_hyperfocal_once=1;
    assert(FM_FocusPreset_graphicsView(&view,1500,1,1));
    assert(view.triangle_x==320&&hyperfocal_snapshot_calls==1&&hyperfocal_matches_calls==1);
    memset(&canary,0xa5,sizeof canary);
    reset(1,0);view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(!visibility_calls&&!hyperfocal_snapshot_calls); /* explicit caption kind must match selection */
    reset(1,0);snap_hyperfocal=1;hyperfocal_target=1510;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(hyperfocal_snapshot_calls==1&&!hyperfocal_matches_calls);
    reset(1,0);snap_hyperfocal=1;hyperfocal_ready=0;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(hyperfocal_snapshot_calls==1&&!scale_calls);
    reset(1,0);snap_hyperfocal=1;frame_change=1;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    reset(1,0);snap_hyperfocal=1;transition=6;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(hyperfocal_matches_calls==1); /* changed target during the final native read */
    reset(1,0);snap_hyperfocal=1;transition=7;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(hyperfocal_matches_calls==1); /* changed optics at the final receipt check */
    reset(1,0);snap_hyperfocal_once=1;transition=5;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    assert(visibility_calls==2&&!hyperfocal_matches_calls); /* selection changed in final read_view */
    reset(1,0);snap_hyperfocal=1;transition=4;view=canary;
    assert(!FM_FocusPreset_graphicsView(&view,1500,1,1)&&!memcmp(&view,&canary,sizeof view));
    for(unsigned int change=1;change<=3;++change){
        reset(1,0x2001);transition=change;view=canary;
        assert(!FM_FocusPreset_graphicsView(&view,1500,1,0)&&!memcmp(&view,&canary,sizeof view));
    }
    reset(0,0);visible=0;view=canary;assert(!FM_FocusPreset_graphicsView(&view,1500,1,0));
    assert(!memcmp(&view,&canary,sizeof view));
    reset(4,0);assert(!FM_FocusPreset_graphicsView(&view,1500,1,0));
    reset(0,0);osd_lens_execution_snapshot=0;assert(!FM_FocusPreset_graphicsView(&view,1500,1,0));
    assert(!FM_FocusPreset_graphicsView(0,1500,1,0));
    return 0;
}
''')
    executable = tmp_path / 'view'
    subprocess.run([cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-include', str(shim), '-include', str(ROOT / 'decomp/mods/targets/xt20-211.h'),
        '-I', str(PRESET), '-I', str(LIB / 'focus/include'), '-I', str(LIB / 'focus/camera/preset-scale/include'),
        '-I', str(ROOT / 'decomp/mods/include'),
        '-I', str(ROOT / 'decomp/mods/lib/osd-image/include'),
        '-I', str(ROOT / 'decomp/mods/lib/hyperfocal/include'),
        '-I', str(ROOT / 'decomp/mods/lib/hyperfocal-distance/include'),
        str(PRESET / 'view.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
