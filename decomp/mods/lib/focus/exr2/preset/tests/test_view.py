"""The EXR II mark's visibility and its place on the built-in lens's distance scale, on host fixtures."""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]

SHIM = r'''
#ifndef PRESET_VIEW_HOST
#define PRESET_VIEW_HOST
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define X70MOD_H
#include <limits.h>
#define X70_SHARED
#define READ(v) (*(volatile __typeof__(v) *)&(v))
struct snap_distance_label {short pulses;char text[6];};
extern const struct snap_distance_label snap_distance_table[];
extern const unsigned int snap_distance_count,snap_triangle_x_count;
extern const unsigned short snap_triangle_x_table[];
int snap_triangle_x(int target);
const struct snap_distance_label *snap_nearest_label(int target);
struct frame_fixture {unsigned int field_ce08;};
struct input_fixture {unsigned int focus_mode,disp_mode;};
extern struct frame_fixture frame_policy;
extern struct input_fixture ui_input_settings;
extern unsigned short ui_current_operation_status[71];
int query_descriptor_style_enabled(void);
int overlay_input_low_flags_are_clear(void);
void x70_osd_image(int x,int y,const void *pixels,unsigned int w,unsigned int h,unsigned int stride);
#endif
'''

NATIVE_STATE = r'''
#define FUJIMOD_NATIVE_FOCUS_ADDRESS (&ui_input_settings.focus_mode)
#define FUJIMOD_NATIVE_DISPLAY_ADDRESS (&ui_input_settings.disp_mode)
#define FUJIMOD_NATIVE_MODE() ((int)READ(frame_policy.field_ce08))
#define FUJIMOD_NATIVE_CREC_INDEX 70
'''


def test_x70_keeps_its_native_visibility_and_fixed_lens_scale(tmp_path):
    driver=r'''
#include <assert.h>
#include "stock.h"
#include "fm_focus_preset.h"
#include "fm_focus_preset_view.h"
struct frame_fixture frame_policy;
struct input_fixture ui_input_settings;
unsigned short ui_current_operation_status[71];
static int style=1,clear=1;
void x70_osd_image(int x,int y,const void *pixels,unsigned int w,unsigned int h,unsigned int stride){
    (void)x;(void)y;(void)pixels;(void)w;(void)h;(void)stride;
}
static int triangle(int target){
    struct FM_FocusPresetView view;
    assert(FM_FocusPreset_graphicsView(&view,target,1,0));
    assert(view.badge_x==84&&view.badge_y==372&&view.triangle_y==430);
    return view.triangle_x;
}

int query_descriptor_style_enabled(void){return style;}
int overlay_input_low_flags_are_clear(void){return clear;}
const struct snap_distance_label snap_distance_table[]={{-119,"INF"},{0,"1m"},{100,"0.5m"},{300,"0.3m"}};
const unsigned int snap_distance_count=4,snap_triangle_x_count=4;
const unsigned short snap_triangle_x_table[]={570,350,250,170};
int main(void){
    for(unsigned int mode=0;mode<14;++mode)
    for(unsigned int state=0;state<10;++state)
    for(unsigned int focus=0;focus<2;++focus)
    for(unsigned int display=0;display<9;++display){
        frame_policy.field_ce08=mode;ui_current_operation_status[70]=state;
        ui_input_settings.focus_mode=focus;ui_input_settings.disp_mode=display;
        assert(FM_FocusPreset_overlayVisible()==(mode==3&&(state==4||state==5)&&focus==0&&(display==0||display==8)));
    }
    frame_policy.field_ce08=3;ui_current_operation_status[70]=4;ui_input_settings.focus_mode=0;ui_input_settings.disp_mode=0;
    style=0;assert(!FM_FocusPreset_overlayVisible());style=1;clear=0;assert(!FM_FocusPreset_overlayVisible());
    assert(snap_nearest_label(-999)==&snap_distance_table[0]);
    assert(snap_nearest_label(50)==&snap_distance_table[1]);
    assert(snap_nearest_label(51)==&snap_distance_table[2]);
    assert(triangle(-999)==570&&triangle(0)==350);
    assert(triangle(50)==300&&triangle(500)==170);
    return 0;
}
'''
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    (tmp_path / 'stock.h').write_text(SHIM)
    (tmp_path / 'x70_osd_image.h').write_text('')
    (tmp_path / 'native_state_target.h').write_text(NATIVE_STATE)
    source, executable = tmp_path / 'driver.c', tmp_path / 'view'
    source.write_text(driver)
    subprocess.run([compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-include', str(tmp_path / 'stock.h'),
                    '-I', str(tmp_path), '-I', str(LIB / 'focus/include'),
                    str(PRESET / 'view.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
