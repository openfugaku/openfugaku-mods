"""The distance row's choices with both real body distance conversions.

Host execution through the declared action; the settings service and the badge
are explicit sinks. Native layout and input belong to the walkthroughs.
"""
from pathlib import Path
import shutil
import subprocess

import pytest

MOD = Path(__file__).resolve().parents[1]
LIB = MOD.parent / 'lib'
PRESET = LIB / 'focus'
DRIVER = r'''
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "fm_action_declare.h"
#include "fm_menu.h"
#include "snap_focus.h"
extern const struct FM_ActionDecl FM_actionDecl_snap_focus_distance, FM_actionDecl_snap_focus;
void SnapFocus_distanceText(struct FM_Text *out);
struct x70_settings_file snap_settings;
int snap_target,snap_min_position=-200,snap_max_position=1200;
unsigned int snap_enabled=1,snap_hyperfocal;
static int saves,recomposed,label_target,labels_available=1,optics=1,taps;
int FM_FocusPreset_available(void){return 1;}
int FM_FocusPreset_hasHyperfocal(void){return optics;}
void snap_recompose(void){++recomposed;}
void FM_NativeSettingsRequestSave(struct x70_settings_file *f, struct FM_NativeSettingsTicket *ticket){assert(f==&snap_settings);(void)ticket; ++saves;}
const char *snap_target_text(int target,char *out){assert(out);label_target=target;return labels_available?"BODY":0;}
void snap_trigger_tap(void){++taps;}
static int text_is(const char *want){struct FM_Text text={0};SnapFocus_distanceText(&text);return !strcmp(text.utf8,want);}
static int allowed(int index){struct FM_ActionOption o={0};FM_actionDecl_snap_focus_distance.option(0,index,&o);return o.allowed;}
int main(void){
    const struct FM_ActionDecl *row=&FM_actionDecl_snap_focus_distance;
    const char *names[]={"OFF","0.3m","1m","1.5m","2m","2.5m","3.5m","5m","INF","HYPERFOCAL"};
#ifdef TEST_MILLIMETERS
    const int targets[]={300,1000,1500,2000,2500,3500,5000,65535};
#else
    const int targets[]={206,-26,-57,-73,-82,-93,-101,-119};
#endif
#ifdef XP4_TARGET
    /* No body here offers HYPERFOCAL, so its menus reserve no choice for it. */
    assert(row->count(0)==9&&row->option_limit==9);
    optics=0;assert(row->count(0)==9&&row->write(0,9)==FM_Result_REJECTED&&row->write(0,8)==FM_Result_DONE);
    assert(row->read(0)==8&&snap_target==targets[7]);
    return 0;
#endif
    assert(row->count(0)==10&&row->option_limit==10);
    for(int i=0;i<10;++i){
        struct FM_ActionOption o={0};row->option(0,i,&o);
        assert(o.key==(uint32_t)i&&o.allowed&&!strcmp(o.caption.utf8,names[i])&&!strcmp(o.name,names[i]));
    }
    for(int i=0;i<8;++i){
        assert(row->write(0,i+1)==FM_Result_DONE);
        assert(snap_target==targets[i]&&snap_enabled&&!snap_hyperfocal);
        assert(row->read(0)==i+1&&saves==i+1&&recomposed==i+1);
        assert(text_is("BODY")&&label_target==targets[i]);
    }
    int saved=snap_target;
    assert(row->write(0,10)==FM_Result_REJECTED&&row->write(0,-1)==FM_Result_REJECTED&&row->write(0,INT_MAX)==FM_Result_REJECTED);
    assert(snap_target==saved&&snap_enabled&&!snap_hyperfocal&&saves==8&&recomposed==8);
    row->write(0,9);assert(snap_target==saved&&snap_enabled&&snap_hyperfocal&&saves==9);
    assert(row->read(0)==9&&text_is("HYPERFOCAL"));
    row->write(0,0);assert(snap_target==saved&&!snap_enabled&&snap_hyperfocal&&saves==10);
    assert(row->read(0)==0&&text_is("OFF"));
    row->write(0,3);assert(snap_target==targets[2]&&snap_enabled&&!snap_hyperfocal&&saves==11);
    labels_available=0;assert(text_is(""));
#ifdef TEST_MILLIMETERS
    /* Saved millimeters and every preset remain usable before a lens range
     * is available. Physical clipping belongs to the movement adapter. */
    snap_min_position=INT_MIN;snap_max_position=INT_MIN;
    for(int i=1;i<=8;++i)assert(allowed(i));
    row->write(0,1);assert(snap_target==300&&saves==12);
#else
    snap_min_position=-74;snap_max_position=-26;
    assert(!allowed(1));
    assert(row->write(0,1)==FM_Result_REJECTED&&snap_target==-57&&saves==11&&recomposed==11);
    row->write(0,4);assert(snap_target==-73&&saves==12);
    snap_min_position=40;snap_max_position=50;assert(row->read(0)==-1);
#endif
    /* A body that cannot read the lens optics offers no HYPERFOCAL. */
    optics=0;assert(row->count(0)==9&&row->write(0,9)==FM_Result_REJECTED&&!snap_hyperfocal);
    FM_actionDecl_snap_focus.run(0);assert(taps==1);
    return 0;
}
'''


@pytest.mark.parametrize('units, platform', [('pulses', []), ('millimeters', []), ('millimeters', ['-DXP4_TARGET=1'])])
def test_presets_use_body_conversion_and_refuse_before_any_publication(tmp_path, units, platform):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs host C compiler')
    (tmp_path / 'fm_features.h').write_text('#define FM_FEATURE(label)\n#define FM_FEATURE_HIDDEN() 0\n')
    (tmp_path / 'stock.h').write_text('''
#ifndef SNAP_MENU_HOST_H
#define SNAP_MENU_HOST_H
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif
''')
    source = tmp_path / 'menu_test.c'
    source.write_text(DRIVER)
    scale = PRESET / 'camera/preset-scale'
    conversion = ([scale / 'saved.c', scale / 'units.c'] if units == 'millimeters'
                  else [PRESET / 'exr2/preset/distance.c'])
    includes = [tmp_path, MOD, PRESET / 'include', LIB / 'focus-preset/include', scale / 'include',
                LIB / 'bindings/include', LIB / 'actions/include', LIB / 'menu-tree/include', LIB / 'menu-kind/include', LIB / 'stock-menu/include', LIB / 'event/include',
                LIB / 'settings/include', LIB / 'json/include', MOD.parent / 'include']
    executable = tmp_path / 'menu-body'
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-variable',
                    '-Wno-unused-function', '-Wno-missing-field-initializers', '-fsanitize=address,undefined', *platform,
                    *(['-DTEST_MILLIMETERS'] if units == 'millimeters' else []), '-include', str(tmp_path / 'stock.h'),
                    *(flag for path in includes for flag in ('-I', str(path))),
                    str(MOD / 'menu.c'), *map(str, conversion), str(LIB / 'json/json.c'),
                    str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
