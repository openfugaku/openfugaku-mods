"""Production XPP UI adapter against explicit host stock-handler fixtures.

Native handler/dispatcher evidence lives in test_ui_machine/test_instant_af;
this grid verifies adapter ownership and routing, not asynchronous autofocus.
"""
from pathlib import Path
import shutil
import subprocess

import pytest


def test_ui_adapter_owns_event_clear_and_routes_only_native_rec_handlers(tmp_path):
    cc=shutil.which('cc')
    if not cc:pytest.skip('needs host C compiler')
    source=Path(__file__).resolve().parents[1]/'ui_body.c'
    target=source.parents[4]/'targets/xt20-211.h'
    driver=tmp_path/'ui-body.c'
    driver.write_text(f'#include "{source}"\n'+r'''
#include <assert.h>
#include <string.h>
volatile unsigned char ui_mode,input_focus_mode,input_record_mode,record_exposure_status;
volatile unsigned short ui_c_rec_state;
_Alignas(4) char ui_info[64];
static unsigned int task,called,menu,lock_action,queued,queued_flags;
int x70_menu_rec_without_active_menu(void){return ui_mode==3&&!menu;}
unsigned int dispatch_current_task(void){return task;}
#define HANDLER(n) int ui_c_rec_action_##n(void){assert(!called);called=n;return -1;}
HANDLER(415) HANDLER(422) HANDLER(423) HANDLER(424)
HANDLER(425) HANDLER(427) HANDLER(428)
int ui_fn_has_lock_action(unsigned int conversion,unsigned int key)
{
    assert(conversion==XPP_SNAP_FN_CONVERSION && key==XPP_SNAP_AF_LOCK_KEY);
    return lock_action;
}
void ui_queue_priority_event(unsigned int code,unsigned int argument,unsigned short flags)
{
    assert(code==XPP_SNAP_AF_LOCK_KEY && !argument);
    ++queued;
    queued_flags=flags;
}
int main(void)
{
    const unsigned int routes[4][2]={{423,427},{424,425},{415,428},{0,422}};
    for(unsigned int mode=0;mode<14;++mode)
    for(unsigned int owner=0;owner<2;++owner)
    for(unsigned int state=0;state<10;++state)
    for(unsigned int release=0;release<2;++release){
        char before[sizeof ui_info];
        ui_mode=mode;task=owner?1:0x41;ui_c_rec_state=state;called=0;
        memset(ui_info,0xa5,sizeof ui_info);memcpy(before,ui_info,sizeof before);
        assert(FM_FocusPreset_uiMode()==mode);
        assert(FM_FocusPreset_recState()==(mode==3&&owner?state:0));
        unsigned int expected=mode==3&&owner&&state>=4&&state<=7?routes[state-4][release]:0;
        assert(FM_FocusPreset_instantAf(release,0)==(expected!=0));
        assert(called==expected&&!memcmp(before,ui_info,sizeof before));
        assert(ui_mode==mode&&ui_c_rec_state==state);
        for(menu=0;menu<2;++menu){
            assert(FM_FocusPreset_recIdle()==(mode==3&&owner&&!menu&&(state==4||state==5)));
            assert(FM_FocusPreset_focusLocked()==(mode==3&&owner&&state==7));
        }
        for(unsigned int focus=0;focus<2;++focus)
        for(unsigned int record=0;record<3;++record)
        for(unsigned int exposure=0;exposure<2;++exposure){
            const unsigned int modes[]={0x12,0x21,0x2c};
            input_focus_mode=focus;input_record_mode=modes[record];record_exposure_status=exposure;
            assert(FM_FocusPreset_modeOk()==(mode==3&&owner&&!focus&&record!=2&&!exposure));
            assert(!memcmp(before,ui_info,sizeof before));
        }
        FM_FocusPreset_consumeInput();
        if(mode==3&&owner){
            const char empty[12]={0};
            assert(!memcmp(ui_info,empty,12));
            assert(!memcmp(ui_info+12,before+12,sizeof before-12));
        }else assert(!memcmp(before,ui_info,sizeof before));
    }
    ui_mode=3;task=1;ui_c_rec_state=4;called=0;
    assert(FM_FocusPreset_instantAf(0,XPP_SNAP_AF_LOCK_KEY));
    assert(called==423 && queued==0);
    called=0;lock_action=1;
    assert(FM_FocusPreset_instantAf(0,XPP_SNAP_AF_LOCK_KEY));
    assert(!called && queued==1 && queued_flags==0);
    assert(FM_FocusPreset_instantAf(1,XPP_SNAP_AF_LOCK_KEY));
    assert(!called && queued==2 && queued_flags==0x800);
    task=2;
    assert(!FM_FocusPreset_instantAf(1,XPP_SNAP_AF_LOCK_KEY));
    assert(queued==2);
    return 0;
}
''')
    exe=tmp_path/'ui-body'
    subprocess.run([cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-include',str(target),
                    str(driver),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


def test_xe3_queues_the_checked_native_mf_press_and_release(tmp_path):
    cc = shutil.which("cc")
    if not cc:
        pytest.skip("needs a host C compiler")
    source = Path(__file__).resolve().parents[1] / "ui_body.c"
    target = source.parents[4] / "targets/xe3-132.h"
    driver = tmp_path / "xe3-ui.c"
    driver.write_text(f'#include "{source}"\n' + r'''
#include <assert.h>
volatile unsigned char ui_mode = 3, input_focus_mode, input_record_mode = 0x21;
volatile unsigned char record_exposure_status;
volatile unsigned short ui_c_rec_state;
_Alignas(4) char ui_info[12];
static unsigned int task = 1, queued;
static unsigned short last_flags;
int x70_menu_rec_without_active_menu(void) { return ui_mode == 3; }
unsigned int dispatch_current_task(void) { return task; }
void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags)
{
    assert(code == 0x2011 && argument == 0);
    ++queued;
    last_flags = flags;
}
int main(void)
{
    for (ui_c_rec_state = 4; ui_c_rec_state <= 9; ++ui_c_rec_state) {
        unsigned int state = ui_c_rec_state;
        int press = state >= 5 && state <= 7;
        int release = state >= 5 && state <= 8;
        queued = 0;
        assert(FM_FocusPreset_recIdle() == (state == 5 || state == 6));
        assert(FM_FocusPreset_focusLocked() == (state == 8));
        assert(FM_FocusPreset_instantAf(0, 0x2024) == press && queued == (unsigned int)press);
        if (press) assert(last_flags == 0);
        assert(FM_FocusPreset_instantAf(1, 0x2a) == release);
        assert(queued == (unsigned int)(press + release));
        if (release) assert(last_flags == 0x800);
    }
    ui_c_rec_state = 5;
    task = 0x45;
    assert(!FM_FocusPreset_instantAf(0, 0x2024) && queued == 0);
    task = 1;
    ui_mode = 4;
    assert(!FM_FocusPreset_instantAf(1, 0x2024) && queued == 0);
    return 0;
}
''')
    executable = tmp_path / "xe3-ui"
    subprocess.run([cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-include", str(target), str(driver), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


def test_xe3_needs_a_visibility_result_for_the_current_output(tmp_path):
    cc = shutil.which("cc")
    if not cc:
        pytest.skip("needs a host C compiler")
    source = Path(__file__).resolve().parents[1] / "visibility.c"
    target = source.parents[4] / "targets/xe3-132.h"
    (tmp_path / "x70mod.h").write_text("#define X70_SHARED\n")
    driver = tmp_path / "xe3-visibility.c"
    driver.write_text(f'#include "{source}"\n' + r'''
#include <assert.h>
volatile unsigned char ui_mode = 3, input_focus_mode, input_display_mode = 8, osd_output_format;
volatile unsigned short ui_c_rec_state = 5;
static volatile unsigned char visibility_snapshot[XPP_SNAP_VISIBILITY_OUTPUT_OFFSET + 1];
volatile unsigned char * volatile osd_visibility_snapshot = visibility_snapshot;
static volatile unsigned int record;
volatile unsigned int * volatile osd_record_state = &record;
int x70_menu_rec_without_active_menu(void) { return 1; }
int main(void)
{
    assert(!FM_FocusPreset_overlayVisible());
    FM_FocusXpp_visibilityPublishResult(3, 1);
    assert(FM_FocusPreset_overlayVisible());
    osd_output_format = 1;
    assert(!FM_FocusPreset_overlayVisible());
    osd_output_format = 0;
    assert(!FM_FocusPreset_overlayVisible());
    osd_output_format = 1;
    FM_FocusXpp_visibilityPublishResult(3, 1);
    assert(!FM_FocusPreset_overlayVisible());
    visibility_snapshot[XPP_SNAP_VISIBILITY_OUTPUT_OFFSET] = 1;
    FM_FocusXpp_visibilityPublishResult(2, 1);
    assert(!FM_FocusPreset_overlayVisible());
    FM_FocusXpp_visibilityPublishResult(3, 0);
    assert(!FM_FocusPreset_overlayVisible());
    FM_FocusXpp_visibilityPublishResult(3, 1);
    assert(FM_FocusPreset_overlayVisible());
    ui_c_rec_state = 8;
    assert(!FM_FocusPreset_overlayVisible());
    return 0;
}
''')
    executable = tmp_path / "xe3-visibility"
    subprocess.run([cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-I", str(tmp_path), "-include", str(target),
                    str(driver), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
