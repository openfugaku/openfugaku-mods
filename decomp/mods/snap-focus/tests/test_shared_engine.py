"""Execute the production Snap engine with explicit host body/queue/timer sinks.

This checks reused behavior across the body boundary. It does not model optics,
native permissions, a timer scheduler, settings persistence or rendered pixels.
"""
from pathlib import Path
import shutil
import subprocess

import pytest


MOD = Path(__file__).resolve().parents[1]
LIB = MOD.parent/'lib'


def test_shared_snap_engine(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    (tmp_path/'x70_menu.h').write_text('''
#ifndef SNAP_HOST_MENU_H
#define SNAP_HOST_MENU_H
int x70_menu_rec_without_active_menu(void);
int x70_menu_post(void (*callback)(void));
#endif
''')
    (tmp_path/'fm_features.h').write_text('extern int hidden;\n#define FM_FEATURE_HIDDEN() hidden\n')
    (tmp_path/'fm_event.h').write_text('''
#define FM_EVENT(event, ...) typedef void (*event##_Handler)(const struct event *)
#define FM_NOTICE_EVENT(...) struct snap_host_notice
#define FM_ON(event, fn) void snap_test_##fn(void) { fn(); }
#define FM_ON_NAMED(event, fn, name) void snap_test_##fn(void) { fn(); }
''')
    source = tmp_path/'engine.c'
    source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "snap_focus.h"
#include "fm_focus_preset_mark.h"
#include "fm_lifetime_timer.h"
#include "x70_menu.h"
extern int snap_overlay_ms, snap_settle_ms;
extern void snap_return_timer(void), snap_double_tap_timer(void);

int snap_target=100, snap_tolerance=2, snap_min_position=-200, snap_max_position=1200;
int snap_overshoot, snap_approach=1, snap_reversal_offset=21;
unsigned int snap_hyperfocal,snap_hyperfocal_once;
static unsigned int bindings_double_tap_ms;
int hidden;
struct x70_settings_file snap_settings;
static unsigned int mode, state, direction;
static int menu_open;
static const struct FM_ControlHold *registered;
static int (*shown)(struct FM_FocusPresetMark *);
static int tracks=1,requests,requested;
void FM_ControlHold_register(struct FM_ControlHold *hold){
    assert(!registered&&!strcmp(hold->action,"snap_focus")&&hold->phase&&hold->claims);registered=hold;
}
unsigned int FM_ControlHold_doubleTapMs(void){return bindings_double_tap_ms;}
void FM_FocusPresetMark_start(int (*wanted)(struct FM_FocusPresetMark *)){assert(!shown);shown=wanted;}
int FM_FocusPreset_available(void){return 1;}
int FM_FocusPreset_tracksPosition(void){return tracks;}
int FM_FocusPreset_request(int target){++requests;requested=target;return 1;}
int x70_menu_rec_without_active_menu(void){return mode==3&&!menu_open;}
static unsigned int context, press_context;
static int capture_allowed, context_on_position, context_on_capture,capture_override,captured_target;
static int target_allowed, context_on_target, context_on_aim, position_on_aim, label_allowed, label_capability;
static int idle, mf, permission, position, moves, amounts[8], af_count, af_phases[8];
static int accepted=1, async_move, timer_stops, post_failure;
static void (*periodic_callback)(void);
static struct x70_timer *periodic_timer;
static int saves, consumes, redraws, timer_failure, posts;
static void (*queued[64])(void);
static void (*timers[8])(void);
static unsigned int periods[8], timer_count;

unsigned int FM_FocusPreset_uiMode(void){return mode;}
unsigned int FM_FocusPreset_recState(void){return state;}
int FM_FocusPreset_recIdle(void){return idle;}
int FM_FocusPreset_focusLocked(void){return mode==3&&state==7;}
int FM_FocusPreset_modeOk(void){return mf;}
int FM_FocusPreset_position(void){if(context_on_position)++context;return position;}
unsigned int FM_FocusPreset_measuredDirection(void){return direction;}
int FM_FocusPreset_positionMatches(int measured){return measured==position;}
int FM_FocusPreset_rawPosition(void){return position;}
unsigned int FM_FocusPreset_direction(void){return direction;}
int FM_FocusPreset_moving(void){return 0;}
int FM_FocusPreset_aim(int target){if(context_on_aim)++context;if(position_on_aim)++position;return target+(direction!=1?snap_reversal_offset:0);}
unsigned int FM_FocusPreset_context(void){return accepted?context:0;}
unsigned int FM_FocusPreset_pressContext(void){return press_context?press_context:FM_FocusPreset_context();}
int FM_FocusPreset_savedTarget(int value,unsigned int dir,int *target){
    if(!capture_allowed)return 0;
    *target=capture_override?captured_target:value-(dir!=1?snap_reversal_offset:0);
    if(context_on_capture)++context;
    return 1;
}
int snap_bound_position(int value){return value<snap_min_position?snap_min_position:value>snap_max_position?snap_max_position:value;}
int FM_FocusPreset_move(int start,int destination,unsigned int rec,int *result){
    assert(rec==state&&start==position&&idle&&accepted);if(!permission)return 0;amounts[moves++]=destination-start;
    if(async_move){accepted=0;idle=0;}*result=0;return 1;
}
int FM_FocusPreset_instantAf(int release,unsigned int key){(void)key;af_phases[af_count++]=release;return 1;}
void FM_FocusPreset_consumeInput(void){++consumes;}
void FM_FocusPreset_redraw(void){++redraws;}
void FM_FocusPreset_text(char *text,int col,int row,int clear){(void)text;(void)col;(void)row;(void)clear;}
int FM_FocusPreset_hyperfocalTarget(int *target){
    if(!target_allowed)return 0;
    *target=200;if(context_on_target)++context;return 1;
}
int FM_FocusPreset_hasTargetText(void){return label_capability;}
const char *FM_FocusPreset_targetText(int target,int hyperfocal,char *out){
    (void)target;(void)hyperfocal;(void)out;return label_allowed?"1m":0;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket){assert(file==&snap_settings);(void)ticket; ++saves;}
int x70_timer_start(struct x70_timer *timer,unsigned int id,unsigned int ms,void (*callback)(void)){
    assert(id==X70_TIMER_ONESHOT||id==X70_TIMER_PERIODIC);if(timer_failure)return -16;
    timer->running=1;
    if(id==X70_TIMER_PERIODIC){
        assert(!periodic_callback);assert(ms==50);periodic_callback=callback;periodic_timer=timer;
    }else{timer->handle=timer_count+1;periods[timer_count]=ms;timers[timer_count++]=callback;}
    return 0;
}
int x70_timer_stop(struct x70_timer *timer){
    if(timer->running){timer->running=0;++timer_stops;}
    if(timer==periodic_timer){periodic_callback=0;periodic_timer=0;}
    return 0;
}
int x70_menu_post(void (*callback)(void)){if(post_failure)return -1;queued[posts++]=callback;return 0;}

static void phase(enum x70_trigger_phase value,unsigned int key){
    registered->phase(value,key);
}
static void reset(void){
    if(periodic_timer)x70_timer_stop(periodic_timer);
    accepted=1;async_move=timer_stops=post_failure=0;
    memset(&snap_runtime,0,sizeof snap_runtime);memset(&snap_log,0,sizeof snap_log);
    mode=3;state=4;direction=1;idle=mf=permission=1;position=10;menu_open=0;
    context=1;press_context=0;capture_allowed=target_allowed=label_allowed=label_capability=1;
    context_on_position=context_on_capture=context_on_target=context_on_aim=position_on_aim=capture_override=0;
    snap_target=100;snap_enabled=1;snap_tolerance=2;snap_overshoot=0;snap_approach=1;
    snap_min_position=-200;snap_max_position=1200;snap_overlay_ms=0;
    snap_hyperfocal=snap_hyperfocal_once=bindings_double_tap_ms=0;
    moves=af_count=saves=consumes=redraws=timer_failure=posts=0;timer_count=0;
}
/* Model the real body: submission loses the accepted sample until the lens
 * completes; physical calibration identity itself remains unchanged. */
static void first_async_tap(void){
    reset();bindings_double_tap_ms=300;async_move=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&!accepted&&!idle&&!saves&&snap_target==100);
}
static void completed(unsigned int epoch){context=epoch;accepted=idle=1;position=100;}
static void tick_capture(void){
    assert(periodic_callback);
    unsigned int before=posts;
    periodic_callback();
    if((unsigned int)posts>before){assert((unsigned int)posts==before+1);queued[before]();}
}
int main(void){
    extern void snap_test_start(void);
    struct FM_FocusPresetMark mark={0};
    snap_test_start();assert(registered&&shown);
    /* A press is claimed in MF or on a focus lock, and never while hidden. */
    reset();assert(registered->claims());
    mf=0;assert(!registered->claims());state=7;assert(registered->claims());
    hidden=1;assert(!registered->claims());hidden=0;
    reset();snap_trigger_tap();assert(moves==1&&amounts[0]==90);
    reset();context=0;snap_trigger_tap();assert(!moves);
    reset();snap_enabled=0;assert(registered->claims());
    snap_trigger_tap();assert(af_count==2&&!moves);
    /* What the mark is asked to show. */
    reset();assert(shown(&mark)&&mark.state==FM_FocusPresetMark_ARMED&&!mark.label&&mark.target==100&&!mark.hyperfocal);
    snap_hyperfocal=1;assert(shown(&mark)&&mark.target==200&&mark.hyperfocal);
    target_allowed=0;assert(!shown(&mark));
    reset();label_capability=0;memset(&mark,0,sizeof mark);assert(shown(&mark)&&mark.label==snap_distance_label);
    reset();snap_enabled=0;assert(!shown(&mark));snap_enabled=1;hidden=1;assert(!shown(&mark));hidden=0;
    /* A body that does not track the lens position: one request at the press. */
    reset();tracks=0;assert(registered->claims());
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(requests==1&&requested==100&&!moves&&!af_count&&!consumes);
    snap_enabled=0;assert(!registered->claims());phase(X70_TRIGGER_PRESS,42);assert(requests==1);
    snap_enabled=1;mf=0;assert(!registered->claims());tracks=1;
    reset();phase(X70_TRIGGER_PRESS,42);assert(moves==0&&snap_runtime.pending);
    phase(X70_TRIGGER_RELEASE,42);assert(moves==1&&amounts[0]==90&&snap_log.short_presses==1);

    reset();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_HOLD,42);
    assert(moves==0&&af_count==1&&af_phases[0]==0);
    phase(X70_TRIGGER_RELEASE,42);assert(af_count==2&&af_phases[1]==1&&moves==0);

    reset();snap_enabled=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(af_count==2&&moves==0);
    reset();mf=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(af_count==2&&moves==0);

    reset();permission=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==0&&snap_log.last_refusal==SNAP_REFUSED_PERMISSION);
    reset();position=99;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==0&&snap_log.at_target==1);

    reset();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_PRESS,43);
    phase(X70_TRIGGER_RELEASE,43);assert(moves==0&&snap_runtime.key==42&&snap_log.refused==1);
    phase(X70_TRIGGER_RELEASE,42);assert(moves==1);

    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(timer_count==1&&periods[0]==300&&timers[0]==snap_double_tap_timer);
    position=100;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==2&&amounts[1]==-90&&snap_target==10&&saves==1&&snap_log.sets==1);

    /* Stored infinity is not a physical counter value and must not be
     * clipped to the physical range during double-tap publication. */
    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    capture_override=1;captured_target=65535;position=100;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(snap_target==65535&&saves==1&&moves==2&&amounts[1]==1100);

    reset();bindings_double_tap_ms=300;timer_failure=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    position=100;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(saves==0&&snap_log.sets==0&&snap_target==100);

    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);timers[0]();
    position=50;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(saves==0&&snap_log.sets==0&&moves==2&&amounts[1]==50);

    reset();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_HOLD,42);phase(X70_TRIGGER_CANCEL,42);
    assert(af_count==2&&af_phases[1]==1&&!snap_runtime.pending&&!snap_runtime.held);
    phase(X70_TRIGGER_RELEASE,42);assert(af_count==2&&moves==0);
    reset();phase(X70_TRIGGER_PRESS,42);idle=0;phase(X70_TRIGGER_RELEASE,42);assert(moves==0);

    reset();snap_target=50;position=100;snap_overshoot=10;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&amounts[0]==-60&&timers[0]==snap_return_timer);
    position=40;timers[0]();assert(moves==1&&posts==1);
    queued[0]();assert(moves==2&&amounts[1]==10);

    reset();snap_target=50;position=100;snap_overshoot=10;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);timers[0]();
    phase(X70_TRIGGER_PRESS,42);queued[0]();assert(moves==1&&!snap_runtime.p2_pending);

    reset();state=7;idle=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(af_count==2&&moves==0);

    reset();direction=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&amounts[0]==111);
    reset();snap_request_hyperfocal();assert(moves==1&&amounts[0]==190&&snap_hyperfocal_once==0);

    reset();phase(X70_TRIGGER_PRESS,42);++context;phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&!saves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);
    reset();context=0;phase(X70_TRIGGER_PRESS,42);context=1;phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&!saves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);
    /* An accepted sample is hidden only while an ordinary lens query is in
     * flight. The retained epoch binds PRESS to the fresh RELEASE sample. */
    reset();accepted=0;press_context=1;phase(X70_TRIGGER_PRESS,42);
    assert(snap_runtime.press_context==1);accepted=1;phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&amounts[0]==90&&snap_log.last_refusal==0);
    reset();accepted=0;phase(X70_TRIGGER_PRESS,42);accepted=1;phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&snap_log.last_refusal==SNAP_REFUSED_POSITION&&snap_refusal_stage==13);
    reset();phase(X70_TRIGGER_PRESS,42);++context;phase(X70_TRIGGER_HOLD,42);
    phase(X70_TRIGGER_RELEASE,42);assert(!af_count&&!moves&&!snap_runtime.pending);
    for(unsigned int ready=0;ready<2;++ready){
        reset();context=0;phase(X70_TRIGGER_PRESS,42);assert(snap_runtime.press_context==0);
        context=ready;phase(X70_TRIGGER_HOLD,42);
        assert(af_count==1&&af_phases[0]==0&&!moves&&snap_runtime.held);
        phase(X70_TRIGGER_RELEASE,42);
        assert(af_count==2&&af_phases[1]==1&&!moves&&!snap_runtime.pending&&!snap_log.refused);
    }
    reset();mf=0;context=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_HOLD,42);
    phase(X70_TRIGGER_RELEASE,42);assert(af_count==2&&af_phases[1]==1&&!moves);
    reset();context_on_position=1;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);

    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);++context;
    position=100;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&!saves&&snap_target==100&&snap_log.last_refusal==SNAP_REFUSED_POSITION);

    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);capture_allowed=0;snap_hyperfocal=1;
    position=100;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&!saves&&snap_target==100&&snap_hyperfocal&&!snap_runtime.set_mode);
    assert(snap_log.last_refusal==SNAP_REFUSED_POSITION);

    reset();bindings_double_tap_ms=300;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);context_on_capture=1;
    position=100;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&!saves&&snap_target==100&&snap_log.last_refusal==SNAP_REFUSED_POSITION);

    reset();snap_target=50;position=100;snap_overshoot=10;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);timers[0]();++context;
    position=40;queued[0]();assert(moves==1&&!snap_runtime.p2_pending);
    /* A lens/frame change during return conversion must be checked before
     * recording either a return or an already-past-target skip. */
    for(int from_position=0;from_position<2;from_position++){
        for(int return_position=40;return_position<=60;return_position+=10){
            reset();snap_target=50;position=100;snap_overshoot=10;
            phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
            assert(moves==1&&snap_log.ring_count==1);timers[0]();
            position=return_position;
            if(from_position)context_on_position=1;else context_on_aim=1;
            queued[0]();
            assert(moves==1&&snap_log.ring_count==1&&!snap_runtime.p2_pending&&!saves);
        }
    }
    /* Same calibration epoch is insufficient if conversion outlives its
     * measured position, including when the old start was already at target. */
    reset();position=snap_target=100;position_on_aim=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&!snap_log.at_target&&!saves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);
    reset();position_on_aim=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&!saves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);
    reset();target_allowed=0;snap_hyperfocal=1;
    int target=12345;assert(!snap_current_target(&target)&&target==12345);
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&!saves&&snap_target==100&&snap_hyperfocal);
    assert(snap_log.last_refusal==SNAP_REFUSED_POSITION);
    reset();target_allowed=0;assert(!snap_request_hyperfocal());
    assert(!moves&&!saves&&!snap_hyperfocal_once&&snap_target==100);
    reset();snap_hyperfocal=1;context_on_target=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!moves&&snap_log.last_refusal==SNAP_REFUSED_POSITION);
    reset();snap_target=50;position=100;snap_overshoot=10;snap_hyperfocal=1;
    /* First schedule a return to a fixed target, then make its live
     * hyperfocal conversion unavailable before queued UI execution. */
    snap_hyperfocal=0;phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    timers[0]();snap_hyperfocal=1;target_allowed=0;position=40;queued[0]();
    assert(moves==1&&!snap_runtime.p2_pending&&!saves);
    /* Second press during motion, completion before second release. */
    first_async_tap();
    phase(X70_TRIGGER_PRESS,42);completed(1);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==2&&saves==1&&snap_target==10&&!snap_log.refused);

    /* The window is consumed at second PRESS, not second RELEASE. */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);timers[0]();completed(1);
    phase(X70_TRIGGER_RELEASE,42);
    assert(moves==2&&saves==1&&snap_target==10&&!snap_log.refused);

    /* Completion after both taps, even after the original 300 ms gesture
     * window, must use the original start, with no move/save while busy. */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(moves==1&&!saves&&snap_target==100&&periodic_callback);
    for(int i=0;i<8;++i){tick_capture();assert(moves==1&&!saves);}
    timers[0]();completed(1);tick_capture();
    assert(moves==2&&saves==1&&snap_target==10&&!periodic_callback&&timer_stops);

    /* A real calibration change must never publish the old frame. */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    completed(2);tick_capture();
    assert(moves==1&&!saves&&snap_target==100&&!periodic_callback);
    assert(snap_log.last_refusal==SNAP_REFUSED_POSITION);

    /* Mode/menu/setting changes cancel rather than replaying the saved
     * gesture when the camera later becomes ready again. */
    for(int change=0;change<3;++change){
        first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
        if(change==0)mode=2;else if(change==1)menu_open=1;else snap_enabled=0;
        tick_capture();completed(1);mode=3;menu_open=0;snap_enabled=1;
        assert(!periodic_callback&&moves==1&&!saves&&snap_target==100);
    }

    /* New input cancels pending capture, including already-posted work. */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    periodic_callback();assert(posts==1);
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_CANCEL,42);
    completed(1);queued[0]();
    assert(moves==1&&!saves&&snap_target==100&&!periodic_callback);

    /* Missing completion is bounded; a late sample cannot resurrect it. */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    for(int i=0;i<40&&periodic_callback;++i)tick_capture();
    assert(!periodic_callback&&moves==1&&!saves&&snap_target==100);
    completed(1);assert(moves==1&&!saves);

    /* A callback already stopping the timer owns STOPPING until its native
     * stop returns. UI input must refuse a restart without spinning or
     * overwriting that owner (the old callback could then stop a new timer). */
    first_async_tap();phase(X70_TRIGGER_PRESS,42);
    snap_runtime.dt_retry_timer_owner=UINT_MAX;
    phase(X70_TRIGGER_RELEASE,42);
    assert(!periodic_callback&&moves==1&&!saves&&snap_target==100);
    assert(snap_runtime.dt_retry_timer_owner==UINT_MAX);
    snap_runtime.dt_retry_timer_owner=0;

    /* Exhausted tokens fail closed, with no wrap to an old queued token. */
    first_async_tap();snap_runtime.dt_retry_generation=UINT_MAX;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!periodic_callback&&moves==1&&!saves&&snap_target==100);
    assert(snap_runtime.dt_retry_generation==UINT_MAX);

    first_async_tap();timer_failure=1;
    phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    assert(!periodic_callback&&moves==1&&!saves&&snap_target==100);

    first_async_tap();phase(X70_TRIGGER_PRESS,42);phase(X70_TRIGGER_RELEASE,42);
    post_failure=1;periodic_callback();
    phase(X70_TRIGGER_CANCEL,42);completed(1);
    assert(moves==1&&!saves&&snap_target==100&&!periodic_callback);

    reset();snap_recompose();assert(!strcmp(snap_runtime.text,"Snap 1m"));
    label_allowed=0;snap_recompose();assert(!snap_runtime.text[0]&&!snap_distance_label[0]);
    label_capability=0;snap_recompose();assert(!strcmp(snap_runtime.text,"Snap 1m"));
    return 0;
}
''')
    # Beside the stand-in, so the declaration reads that fm_event.h.
    (tmp_path/'fm_settings_changed.h').write_text((LIB/'event/include/fm_settings_changed.h').read_text())
    executable = tmp_path/'engine'
    includes = [tmp_path, MOD, LIB/'focus/include', LIB/'focus-preset/include', LIB/'bindings/include',
                LIB/'settings/include', LIB/'json/include', LIB/'lifetime/include', MOD.parent/'include']
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                    *(arg for path in includes for arg in ('-I', str(path))),
                    str(MOD/'snap_focus.c'), str(LIB/'focus-preset/focus_preset.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True, timeout=10)
