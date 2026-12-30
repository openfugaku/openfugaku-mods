"""Production X70 body adapter with explicit host stock-state/effect fixtures.

Host structures provide field names, not firmware layouts. No native code,
physical motion, memory-map compatibility or pixels are qualified here.
"""
from pathlib import Path
import shutil
import subprocess

import pytest

MOD = Path(__file__).resolve().parents[1]


def test_x70_adapter_preserves_native_gates_units_and_dispatch(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    shim = tmp_path/'stock.h'
    shim.write_text(r'''
#ifndef FM_TEST_STOCK_H
#define FM_TEST_STOCK_H
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define X70_SHARED
#define READ(value) (*(volatile __typeof__(value) *)&(value))
#define FM_SNAP_FOCUS_RING_GATE __builtin_offsetof(struct frame_fixture, field_e350)
#define FM_SNAP_FOCUS_REVERSAL_OFFSET 21
#define SNAP_REDRAW 2
struct frame_fixture {unsigned int field_ce08, field_e350, current_setting, field_0004, sub_8;};
struct input_fixture {unsigned int focus_mode, record_mode;};
struct cursor_fixture {unsigned int active_1368;};
struct lens_fixture {unsigned int direction; short position; unsigned int motion;};
extern struct frame_fixture frame_policy;
extern struct input_fixture ui_input_settings;
extern struct cursor_fixture menu_cursor;
extern struct lens_fixture focus_state;
extern unsigned short ui_current_operation_status[71];
int ui_update_record_release_eligibility(int);
void ui_frame_set_field_f758(unsigned short);
void ui_request_execution5f_with_policy_event_class(int);
int ui_record_control_dispatch_candidate(void);
void ui_machine_70_action_268(void),ui_machine_70_action_271(void),ui_machine_70_action_270(void);
void ui_machine_70_action_272(void),ui_u_route_record_focus_setting_state(void);
int record_mode_read_position(void),playback_post_event_41e9(int);
void overlay_set_aux_text(char *,int,int,int,int);
int x70_osd_code_loaded(void (*)(char *,int,int,int,int));
#endif
''')
    (tmp_path/'native_state_target.h').write_text(r'''
#define FUJIMOD_NATIVE_FOCUS_ADDRESS (&ui_input_settings.focus_mode)
#define FUJIMOD_NATIVE_MODE() ((int)READ(frame_policy.field_ce08))
#define FUJIMOD_NATIVE_CREC_INDEX 70
''')
    (tmp_path/'x70_osd_image.h').write_text('/* Explicit declarations in stock.h. */\n')
    source = tmp_path/'body.c'
    source.write_text(r'''
#include <assert.h>
#include "stock.h"
#include "fm_focus_preset.h"
struct frame_fixture frame_policy;
struct input_fixture ui_input_settings;
struct cursor_fixture menu_cursor;
struct lens_fixture focus_state;
unsigned short ui_current_operation_status[71];
static int permission,permission_calls,position_during_permission,setter,request,dispatch,af,readback,loaded,drawn,colors[2],redraw;
int ui_update_record_release_eligibility(int value){assert(value==0);++permission_calls;if(position_during_permission)readback=0;return permission;}
void ui_frame_set_field_f758(unsigned short value){assert(permission_calls==1);setter=value;}
void ui_request_execution5f_with_policy_event_class(int value){assert(setter==0xff85);request=value;}
int ui_record_control_dispatch_candidate(void){++dispatch;return 17;}
void ui_machine_70_action_268(void){af=268;}
void ui_machine_70_action_271(void){af=271;}
void ui_machine_70_action_270(void){af=270;}
void ui_machine_70_action_272(void){af=272;}
void ui_u_route_record_focus_setting_state(void){af=269;}
int record_mode_read_position(void){return readback;}
int playback_post_event_41e9(int value){redraw=value;return 0;}
int x70_osd_code_loaded(void (*fn)(char *,int,int,int,int)){assert(fn==overlay_set_aux_text);return loaded;}
void overlay_set_aux_text(char *text,int column,int row,int a,int b){
    assert(text[0]=='x'&&column==13&&row==1);++drawn;colors[0]=a;colors[1]=b;
}
int main(void){
    assert(snap_target==-26&&snap_tolerance==2&&snap_reversal_offset==21);
    ui_input_settings.focus_mode=0;ui_input_settings.record_mode=0x21;
    assert(FM_FocusPreset_modeOk());frame_policy.field_e350=1;assert(!FM_FocusPreset_modeOk());
    frame_policy.field_e350=0;ui_input_settings.focus_mode=1;assert(!FM_FocusPreset_modeOk());
    ui_input_settings.focus_mode=0;ui_input_settings.record_mode=0x12;assert(!FM_FocusPreset_modeOk());
    ui_input_settings.record_mode=0x21;frame_policy.field_ce08=3;
    for(unsigned int s=0;s<10;++s){ui_current_operation_status[70]=s;assert(FM_FocusPreset_recIdle()==(s==4||s==5));}
    ui_current_operation_status[70]=4;menu_cursor.active_1368=1;assert(!FM_FocusPreset_recIdle());
    menu_cursor.active_1368=0;frame_policy.field_ce08=4;assert(!FM_FocusPreset_recIdle());
    frame_policy.field_ce08=3;ui_current_operation_status[70]=7;assert(FM_FocusPreset_focusLocked());
    int target=0;assert(FM_FocusPreset_context()==1);
    focus_state.direction=1;assert(FM_FocusPreset_aim(100)==100&&FM_FocusPreset_savedTarget(100,1,&target)&&target==100);
    focus_state.direction=0;assert(FM_FocusPreset_aim(100)==121&&FM_FocusPreset_savedTarget(121,0,&target)&&target==100);
    snap_min_position=-30;snap_max_position=50;
    assert(FM_FocusPreset_savedTarget(100,1,&target)&&target==50);
    assert(FM_FocusPreset_savedTarget(-50,0,&target)&&target==-30);
    assert(!FM_FocusPreset_savedTarget(100,1,0));
    snap_min_position=-200;snap_max_position=1200;
    assert(snap_bound_position(-300)==-200&&snap_bound_position(1200)==1146);
    snap_min_position=-1000;assert(snap_bound_position(-1000)==-256);
    snap_max_position=500;assert(snap_bound_position(600)==500);
    readback=0xff85;assert(FM_FocusPreset_position()==-123);
    assert(FM_FocusPreset_positionMatches(-123)&&!FM_FocusPreset_positionMatches(-122));
    focus_state.position=-50;focus_state.motion=2;assert(FM_FocusPreset_rawPosition()==-50&&FM_FocusPreset_moving());
    int result=99;permission=0;assert(!FM_FocusPreset_move(-123,-246,4,&result));
    assert(permission_calls==1&&setter==0&&request==0&&dispatch==0&&result==99);
    permission_calls=0;permission=1;assert(FM_FocusPreset_move(-123,-246,4,&result));
    assert(setter==0xff85&&request==2&&dispatch==1&&result==17);
    permission_calls=0;result=99;
    assert(!FM_FocusPreset_move(-124,-246,4,&result)&&!permission_calls&&result==99);
    assert(!FM_FocusPreset_move(-123,-246,4,0)&&!permission_calls);
    readback=-32767;assert(!FM_FocusPreset_move(-32767,32767,4,&result)&&!permission_calls);
    readback=-123;position_during_permission=1;
    assert(!FM_FocusPreset_move(-123,-246,4,&result)&&permission_calls==1&&result==99&&dispatch==1);
    position_during_permission=0;
    const int expected[4][2]={{268,271},{269,270},{0,272},{270,270}};
    for(unsigned int s=4;s<=7;++s)for(int release=0;release<=1;++release){
        ui_current_operation_status[70]=s;af=0;int before=dispatch;
        int accepted=FM_FocusPreset_instantAf(release,0);
        assert(af==expected[s-4][release]);assert(accepted==(af!=0));assert(dispatch==before+accepted);
    }
    ui_current_operation_status[70]=0;assert(!FM_FocusPreset_instantAf(0,0));
    frame_policy.current_setting=frame_policy.field_0004=frame_policy.sub_8=123;
    FM_FocusPreset_consumeInput();assert(!frame_policy.current_setting&&!frame_policy.field_0004&&!frame_policy.sub_8);
    FM_FocusPreset_text("x",13,1,0);assert(!drawn);loaded=1;
    FM_FocusPreset_text("x",13,1,0);assert(drawn==1&&colors[0]==0&&colors[1]==8);
    FM_FocusPreset_text("x",13,1,1);assert(drawn==2&&colors[0]==255&&colors[1]==255);
    FM_FocusPreset_redraw();assert(redraw==2);
    return 0;
}
''')
    executable = tmp_path/'body'
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                    '-include', str(shim), '-I', str(tmp_path), '-I', str(MOD.parents[1]/'include'),
                    str(MOD/'body.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
