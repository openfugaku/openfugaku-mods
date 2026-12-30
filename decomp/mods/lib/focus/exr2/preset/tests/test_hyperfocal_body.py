"""Actual shared selector and X70 formula with explicit display/label fixtures.

This qualifies host behavior, not XPP calibration, firmware builds or rendering.
"""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]
LIBRARY = LIB/'hyperfocal'
DISTANCE = LIB/'hyperfocal-distance'


def test_hyperfocal_geometry_and_labels_belong_to_body(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    shim = tmp_path/'stock.h'
    shim.write_text('''
#ifndef SNAP_HYPERFOCAL_HOST_H
#define SNAP_HYPERFOCAL_HOST_H
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define X70_SHARED
#define READ(value) (*(volatile __typeof__(value) *)&(value))
extern const unsigned int snap_distance_count;
struct snap_distance_label { short pulses; char text[6]; };
const struct snap_distance_label *snap_nearest_label(int target);
#endif
''')
    source = tmp_path/'hyper_test.c'
    source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "stock.h"
#include "fm_focus_preset.h"
#include "fm_focus_preset_target.h"
struct snap_display_state;
struct snap_display_state *ov48u_record_state;
int snap_target=-26,snap_coc_um=20;
unsigned int snap_hyperfocal,snap_hyperfocal_once;
const unsigned int snap_distance_count=1;
static int label_target;
static const struct snap_distance_label label={-26,"1m"};
const struct snap_distance_label *snap_nearest_label(int target){label_target=target;return &label;}
int main(void){
    unsigned short display[0x138/2]={0};
    ov48u_record_state=(struct snap_display_state *)display;
    assert(FM_FocusPreset_hasTargetText());
    int target=12345;
    assert(snap_current_target(&target)&&target==-26);
    char out[10];memset(out,0xa5,sizeof out);
    assert(!strcmp(snap_target_text(-26,out+1),"1m")&&label_target==-26);
    assert((unsigned char)out[1]==0xa5); /* normal label is the body's table */
    snap_hyperfocal=1;
    const unsigned int apertures[]={280,800,1100,1600,0,2200};
    const int targets[]={-105,-77,-61,-34,-105,-34};
    const char *texts[]={"H 6.5m","H 2.2m","H 1.6m","H 1.1m","H 6.5m","H 1.1m"};
    for(unsigned int i=0;i<sizeof targets/sizeof targets[0];++i){
        display[0x136/2]=(unsigned short)apertures[i];
        assert(snap_current_target(&target)&&target==targets[i]);
        assert(snap_target_text(target,out+1)==out+1&&!strcmp(out+1,texts[i]));
        assert((unsigned char)out[0]==0xa5&&(unsigned char)out[9]==0xa5);
        assert(snap_target==-26);
    }
    ov48u_record_state=0;
    assert(snap_current_target(&target)&&target==-105);
    snap_hyperfocal=0;snap_hyperfocal_once=1;
    assert(snap_current_target(&target)&&target==-105);
    snap_coc_um=0;
    assert(snap_current_target(&target)&&target==-119);
    assert(!strcmp(snap_target_text(target,out+1),"H INF"));
    snap_hyperfocal_once=0;
    assert(snap_current_target(&target)&&target==-26);
    assert(!strcmp(snap_target_text(target,out+1),"1m"));
    return 0;
}
''')
    executable = tmp_path/'hyper_test'
    subprocess.run([compiler,'-std=gnu11','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-omit-frame-pointer',
        '-include',str(shim),'-I',str(tmp_path),'-I',str(LIB/'focus/include'),'-I',str(LIB/'focus-preset/include'),'-I',str(LIBRARY/'include'),
        '-I',str(DISTANCE/'include'),
        str(LIB/'focus-preset/focus_preset.c'),str(PRESET/'hyperfocal.c'),str(LIBRARY/'x70.c'),str(source),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
