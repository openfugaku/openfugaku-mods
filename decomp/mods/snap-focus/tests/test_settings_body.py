"""Production settings codec and X70 calibration, with host settings-service sinks.

The real generated JSON parser/writer runs here. This does not qualify SD card
persistence, firmware compilation, interchangeable lenses or physical calibration.
"""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
from pathlib import Path
import shutil
import subprocess

import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

MOD = Path(__file__).resolve().parents[1]
SETTINGS = MOD.parent / 'lib/settings'
SCALE = MOD.parent / 'lib/focus/camera/preset-scale'


def _pulses(tmp_path):
    settings_output = settings_generated()
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    shim = tmp_path / 'stock.h'
    shim.write_text('''
#ifndef SNAP_SETTINGS_HOST_H
#define SNAP_SETTINGS_HOST_H
#define SNAP_FOCUS_H
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#include "x70mod.h"
#undef X70_SHARED
#define X70_SHARED
#include "x70_settings.h"
#include "fm_focus_preset.h"
extern unsigned int snap_enabled;
extern struct x70_settings_file snap_settings;
void snap_recompose(void);
#endif
''')
    source = tmp_path / 'settings_test.c'
    source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "stock.h"
#include "fm_focus_preset.h"
#include "x70_json.h"
#include "generated/snap_focus.h"

int snap_target=-26, snap_min_position=-200, snap_max_position=1200;
unsigned int snap_enabled=1, snap_hyperfocal;
static int recomposed, redrawn;
void snap_recompose(void){++recomposed;}
void FM_FocusPreset_redraw(void){++redrawn;}
int x70_settings_parse(struct x70_settings_file *file,int length){
    return file->decode(file->buffer,length);
}
int x70_settings_format(struct x70_settings_file *file){
    struct x70_json_writer w=X70_JSON_WRITER(file->buffer,file->buffer_size);
    if(file->encode(&w)<0)return -22;
    return x70_json_finish(&w);
}
static void decode(const char *text,int status){
    assert(snap_settings.decode(text,(int)strlen(text))==status);
}
int main(void){
    const double distances[]={0,0.3,1,1.5,2,2.5,3.5,5};
    const int targets[]={-119,206,-26,-57,-73,-82,-93,-101};
    for(unsigned int i=0;i<sizeof targets/sizeof targets[0];++i){
        int target=12345;double meters=-1;
        assert(!FM_FocusPreset_distanceToTarget(distances[i],&target));assert(target==targets[i]);
        assert(!FM_FocusPreset_targetToDistance(target,&meters));
        int restored=12345;assert(!FM_FocusPreset_distanceToTarget(meters,&restored));assert(restored==target);
    }
    int output=12345;double meters=12345;
    assert(FM_FocusPreset_distanceToTarget(0.0185,&output)==-22&&output==12345);
    assert(FM_FocusPreset_distanceToTarget(0.02,&output)==-22&&output==12345);
    assert(FM_FocusPreset_targetToDistance(1201,&meters)==-22&&meters==12345);
    assert(FM_FocusPreset_targetToDistance(-201,&meters)==-22&&meters==12345);
    snap_min_position=-100;assert(FM_FocusPreset_distanceToTarget(0,&output)==-22&&output==12345);
    snap_min_position=-200;

    decode("{\"distance_m\":1.5,\"enabled\":false,\"hyperfocal\":true}",1);
    assert(snap_target==-57&&!snap_enabled&&snap_hyperfocal);
    const char *invalid[]={"{\"distance_m\":0.02,\"enabled\":true,\"hyperfocal\":false}",
        "{\"distance_m\":-1}","{\"distance_m\":1.5,\"hold_ms\":500}",
        "{\"distance_m\":null}","{\"distance_m\":1,\"distance_m\":2}"};
    for(unsigned int i=0;i<sizeof invalid/sizeof invalid[0];++i){
        decode(invalid[i],-22);assert(snap_target==-57&&!snap_enabled&&snap_hyperfocal);
    }
    char json[1024];struct x70_json_writer w=X70_JSON_WRITER(json,sizeof json);
    assert(!snap_settings.encode(&w));assert(x70_json_finish(&w)>0);
    settings_snap_focus_t parsed;
    assert(!json_parse_settings_snap_focus(json,&parsed));
    assert(!parsed.enabled&&parsed.hyperfocal&&parsed.distance_m>1.49&&parsed.distance_m<1.51);
    snap_target=1201;w=(struct x70_json_writer)X70_JSON_WRITER(json,sizeof json);
    assert(snap_settings.encode(&w)==-22&&w.length==0);
    decode("{}",1);assert(snap_target==-26&&snap_enabled&&!snap_hyperfocal);
    snap_settings.applied(1);assert(recomposed==1&&redrawn==1);
    return 0;
}
''')
    executable = tmp_path / 'settings-body'
    subprocess.run([
        compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
        '-Wno-misleading-indentation', '-Wno-unused-function',
        '-fsanitize=address,undefined', '-include', str(shim),
        '-I', str(tmp_path), '-I', str(MOD), '-I', str(MOD.parent / 'lib/focus/include'), '-I', str(SETTINGS), '-I', str(settings_output), '-I', str(SETTINGS / 'include'), "-I", str(SETTINGS.parent / 'json/include'),
        '-I', str(SETTINGS.parent.parent / 'include'), '-I', str(SETTINGS.parent / 'event/include'),
        '-I', str(settings_output), str(MOD / 'settings.c'),
        str(MOD.parent / 'lib/focus/exr2/preset/distance.c'), str(SETTINGS / 'json.c'), str(SETTINGS.parent / 'json/json.c'),
        str(settings_output / 'snap_focus.c'), str(settings_output / 'actions.c'),
        str(settings_output / 'bindings.c'), str(source), '-o', str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def _millimeters(tmp_path):
    settings_output = settings_generated()
    compiler = shutil.which('cc')
    if not compiler: pytest.skip('needs host C compiler')
    shim = tmp_path/'stock.h'
    shim.write_text('''
#ifndef SNAP_SETTINGS_HOST_H
#define SNAP_SETTINGS_HOST_H
#define SNAP_FOCUS_H
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#include "x70mod.h"
#undef X70_SHARED
#define X70_SHARED
#include "x70_settings.h"
#include "fm_focus_preset.h"
extern unsigned int snap_enabled;
extern struct x70_settings_file snap_settings;
void snap_recompose(void);
#endif
''')
    source = tmp_path/'settings_test.c'
    source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "stock.h"
#include "fm_focus_preset.h"
#include "x70_json.h"
#include "generated/snap_focus.h"
int snap_target=1000;
unsigned int snap_enabled=1,snap_hyperfocal;
static int recomposed,redrawn;
void snap_recompose(void){++recomposed;}
void FM_FocusPreset_redraw(void){++redrawn;}
int x70_settings_parse(struct x70_settings_file *f,int length){return f->decode(f->buffer,length);}
int x70_settings_format(struct x70_settings_file *f){
    struct x70_json_writer w=X70_JSON_WRITER(f->buffer,f->buffer_size);
    if(f->encode(&w)<0)return -22;
    return x70_json_finish(&w);
}
int main(void){
    const double distances[]={0.3,1,1.5,2,2.5,3.5,5,0};
    const int targets[]={300,1000,1500,2000,2500,3500,5000,65535};
    const char *inputs[]={"{\"distance_m\":0.3}","{\"distance_m\":1}",
        "{\"distance_m\":1.5}","{\"distance_m\":2}","{\"distance_m\":2.5}",
        "{\"distance_m\":3.5}","{\"distance_m\":5}","{\"distance_m\":0}"};
    for(unsigned int i=0;i<8;++i){
        int target=-1;double meters=-1;
        assert(!FM_FocusPreset_distanceToTarget(distances[i],&target)&&target==targets[i]);
        assert(!FM_FocusPreset_targetToDistance(target,&meters)&&meters==distances[i]);
        assert(snap_settings.decode(inputs[i],(int)strlen(inputs[i]))==1);
        assert(snap_target==targets[i]&&snap_enabled&&!snap_hyperfocal);
        char json[1024];struct x70_json_writer w=X70_JSON_WRITER(json,sizeof json);
        assert(!snap_settings.encode(&w)&&x70_json_finish(&w)>0);
        settings_snap_focus_t parsed;
        assert(!json_parse_settings_snap_focus(json,&parsed)&&parsed.distance_m==distances[i]);
        snap_target=42;assert(snap_settings.decode(json,(int)strlen(json))==1);
        assert(snap_target==targets[i]);
    }
    const char *selected="{\"distance_m\":1.5,\"enabled\":false,\"hyperfocal\":true}";
    assert(snap_settings.decode(selected,(int)strlen(selected))==1);
    assert(snap_target==1500&&!snap_enabled&&snap_hyperfocal);
    const char *invalid[]={"{\"distance_m\":0.0001}","{\"distance_m\":65.535}",
        "{\"distance_m\":100}","{\"distance_m\":-1}","{\"distance_m\":null}",
        "{\"distance_m\":1,\"distance_m\":2}","{\"distance_m\":1,\"unknown\":true}"};
    for(unsigned int i=0;i<sizeof invalid/sizeof invalid[0];++i){
        assert(snap_settings.decode(invalid[i],(int)strlen(invalid[i]))==-22);
        assert(snap_target==1500&&!snap_enabled&&snap_hyperfocal);
    }
    int output=42;double meters=42;
    assert(FM_FocusPreset_distanceToTarget(1,0)==-22);
    assert(FM_FocusPreset_distanceToTarget(-1,&output)==-22&&output==42);
    assert(FM_FocusPreset_targetToDistance(0,&meters)==-22&&meters==42);
    assert(FM_FocusPreset_targetToDistance(-1,&meters)==-22&&meters==42);
    assert(FM_FocusPreset_targetToDistance(65536,&meters)==-22&&meters==42);
    assert(FM_FocusPreset_targetToDistance(1000,0)==-22);
    snap_target=65536;
    char json[1024];struct x70_json_writer w=X70_JSON_WRITER(json,sizeof json);
    assert(snap_settings.encode(&w)==-22&&w.length==0);
    assert(snap_settings.decode("{}",2)==1&&snap_target==1000&&snap_enabled&&!snap_hyperfocal);
    snap_settings.applied(1);assert(recomposed==1&&redrawn==1);
    return 0;
}
''')
    executable = tmp_path/'settings-body'
    subprocess.run([compiler,'-std=gnu11','-Wall','-Wextra','-Werror',
        '-Wno-misleading-indentation','-Wno-unused-function','-fsanitize=address,undefined',
        '-include',str(shim),'-I',str(tmp_path),'-I',str(MOD),'-I',str(MOD.parent/'lib/focus/include'),'-I',str(SCALE/'include'),'-I',str(SETTINGS),
        '-I',str(settings_output), '-I', str(SETTINGS/'include'), "-I", str(SETTINGS.parent/'json/include'),'-I',str(settings_output),
        '-I',str(SETTINGS.parent.parent/'include'),'-I',str(SETTINGS.parent/'event/include'),
        str(MOD/'settings.c'),str(SCALE/'saved.c'),str(SCALE/'units.c'),
        str(SETTINGS/'json.c'), str(SETTINGS.parent/'json/json.c'),str(settings_output / 'snap_focus.c'),
        str(settings_output / 'actions.c'),str(settings_output / 'bindings.c'),
        str(source),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)


def test_settings_uses_body_calibration_before_publishing(tmp_path):
    for body in (_pulses, _millimeters):
        directory = tmp_path / body.__name__
        directory.mkdir()
        body(directory)
