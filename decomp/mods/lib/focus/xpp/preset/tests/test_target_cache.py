"""Actual cache, incremental validator and XPP post queue with explicit inputs.

Host execution: frame publications, native arithmetic, UI transport and modes
are fixtures. This is not native lens/RTOS or physical-bound qualification.
"""
from pathlib import Path
import shutil
import subprocess
import sys

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]
POST=LIB/'menu/xpp/post.c'
POST_INCLUDES=[LIB/path for path in ('menu/xpp/include','input/include','elapsed/include')]
# post.c's weak hooks (xpp_menu_navigation_event, xpp_menu_post_drained) stay undefined; Apple's linker needs telling.
LINK_FLAGS=('-Wl,-undefined,dynamic_lookup',) if sys.platform=='darwin' else ()


def test_window_jobs_coalesce_resume_and_only_publish_a_current_complete_frame(tmp_path):
    cc=shutil.which('cc')
    if not cc:pytest.skip('needs host C compiler')
    (tmp_path/'x70mod.h').write_text('#define X70_SHARED\n')
    (tmp_path/'x70_menu.h').write_text('''
#ifndef SNAP_HOST_QUEUE_H
#define SNAP_HOST_QUEUE_H
int x70_menu_post(void (*callback)(void));
int x70_menu_post_continuation(void (*callback)(void));
int xpp_menu_post_pending(void (*callback)(void));
#endif
''')
    (tmp_path/'fm_hook.h').write_text('''
#define FM_HOOK_ENTRY_ARGS(target,handler,...)
#define FM_ENTRY_ARGS_STOCK(handler,type) \
    ({__typeof__(type) *p;__asm__("" : "=r"(p) : "0"(handler##_stock));p;})
''')
    (tmp_path/'xpp_settings.h').write_text('int FM_XppUi_started(void);\n')
    (tmp_path/'gen').mkdir()
    (tmp_path/'gen/menu_target.generated.h').write_text('#define MENU_UI_MESSAGE_SIZE 0x34u\n')
    driver=tmp_path/'cache_test.c'
    driver.write_text(f'#include "{POST}"\n#include "{PRESET/"reference.c"}"\n#include "{PRESET/"target_cache.c"}"\n'+r'''
#include <assert.h>
#include <string.h>
volatile unsigned char ui_mode=3;
static unsigned int task=1,available=1,transport_fail,mapping_fail,begin_fail,mutation;
static unsigned int fifo[256],head,tail,begins,maps,dummies;
static struct FM_FocusXppFrameSample frame={1,1,{32,1,0,25}};
unsigned int dispatch_current_task(void){return task;}
int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *out)
{if(!available)return 0;*out=frame;return 1;}
int ui_post_message(const struct ui_message *message)
{
    assert(message->code==XPP_MENU_POST_CODE);
    if(transport_fail)return 1;
    assert(tail<256);fifo[tail++]=message->argument;return 0;
}
char ui_screen_request[8];
void ui_screen_request_send(void *request){(void)request;}
void ui_next_event_hook_stock(void){}
int xpp_menu_entries_key(unsigned int *code,unsigned int flags){(void)code;(void)flags;return 0;}
int xpp_menu_input(unsigned int code,unsigned int argument,unsigned int flags)
{(void)code;(void)argument;(void)flags;return 0;}
int xpp_menu_input_rewrite(unsigned int *code){(void)code;return 0;}
int FM_XppUi_started(void){return 1;}
int lens_reference_offset(int c,unsigned int v){assert(!c&&!v);return 0;}
unsigned int lens_mapping_profile_count(void){return 2;}
int lens_map_profile_position(int p,int c,int from,int to,int a,int b,unsigned int d)
{
    assert(!c&&!from&&!a&&!b&&d<=1);++maps;
    if(mutation){
        unsigned int change=mutation;mutation=0;
        if(change==1)++frame.context;
        if(change==2)frame.frame.iris^=1;
        if(change==3)++frame.frame.context;
        if(change==4){++frame.serial;++frame.frame.position;frame.frame.direction^=1;}
        if(change==5)ui_mode=12;
        if(change==6)available=0;
    }
    return mapping_fail&&p==64?-999:p+to*10;
}
int lens_correct_reference_context(int c,int v,unsigned int context,int p)
{assert(!c&&!v);return p+(int)context-25;}
int lens_correct_focus_direction(int p,unsigned int from,unsigned int to)
{assert(from==1&&to<=1);return p+(to==0?2:0);}
int lens_build_focus_range(int op,int sel,int c,int v,unsigned int iris,short *first,short *last,
    unsigned int context,unsigned int a,unsigned int margins,unsigned int b,unsigned int options)
{
    assert(!op&&!sel&&!c&&!v&&!iris&&context==25&&!a&&!margins&&!b&&!options);
    ++begins;*first=0;*last=128;return !begin_fail;
}
static void pump(void){assert(head<tail);run_posted(fifo[head++]);}
static void drain(void){unsigned int budget=64;while(head<tail){assert(budget--);pump();}}
static void dummy(void){if(head==tail)assert(!xpp_menu_post_pending(dummy));++dummies;}
static void reset(void)
{
    memset(&cache,0,sizeof cache);memset(posted,0,sizeof posted);
    task=available=1;ui_mode=3;head=tail=begins=maps=dummies=0;
    transport_fail=mapping_fail=begin_fail=mutation=0;
    frame=(struct FM_FocusXppFrameSample){1,1,{32,1,0,25}};
}
static void unchanged(struct FM_FocusXppTargetSample *out)
{unsigned char original[sizeof *out];memset(original,0xa5,sizeof original);assert(!memcmp(out,original,sizeof original));}
static void warm(struct FM_FocusXppTargetSample *out)
{assert(!FM_FocusXpp_targetSnapshot(out));drain();assert(FM_FocusXpp_targetSnapshot(out));}
int main(void)
{
    struct FM_FocusXppTargetSample out;
    struct posted queue_before[POST_SLOTS];
    reset();assert(!xpp_menu_post_pending(0)&&!xpp_menu_post_pending(dummy));
    assert(!x70_menu_post(dummy));memcpy(queue_before,posted,sizeof posted);
    assert(xpp_menu_post_pending(dummy)&&!memcmp(queue_before,posted,sizeof posted));
    pump();assert(dummies==1&&!xpp_menu_post_pending(dummy));

    reset();memset(&out,0xa5,sizeof out);
    for(int i=0;i<5;++i){assert(!FM_FocusXpp_targetSnapshot(&out));unchanged(&out);}
    assert(begins==1&&tail-head==1&&maps==0);
    for(int i=0;i<4;++i){unsigned int before=maps;pump();assert(maps-before==64);unchanged(&out);}
    pump();assert(maps==258&&head==tail); /* 129 refs, both directions */
    assert(FM_FocusXpp_targetSnapshot(&out));
    assert(out.window.minimum==0&&out.window.maximum==128&&out.lens.context==1);
    ++frame.serial;frame.frame.position=77;frame.frame.direction=0;
    assert(FM_FocusXpp_targetSnapshot(&out)&&out.lens.serial==2&&out.lens.frame.position==77);
    assert(out.lens.frame.direction==0&&begins==1&&head==tail);
    available=0;memset(&out,0xa5,sizeof out);
    assert(!FM_FocusXpp_targetSnapshot(&out));unchanged(&out);
    available=1;assert(FM_FocusXpp_targetSnapshot(&out)&&begins==1);

    /* Every compatibility dimension restarts; position/direction/serial do not. */
    for(int change=1;change<=3;++change){
        reset();memset(&out,0xa5,sizeof out);warm(&out);
        if(change==1)++frame.context;
        if(change==2)frame.frame.iris=1;
        if(change==3)++frame.frame.context;
        memset(&out,0xa5,sizeof out);assert(!FM_FocusXpp_targetSnapshot(&out));unchanged(&out);
        assert(begins==2&&tail-head==1);drain();assert(FM_FocusXpp_targetSnapshot(&out));
        assert(out.lens.context==frame.context&&out.lens.frame.iris==frame.frame.iris);
    }
    /* No partial check/result survives a context change during native math. */
    for(int change=1;change<=6;++change){
        reset();memset(&out,0xa5,sizeof out);assert(!FM_FocusXpp_targetSnapshot(&out));
        struct snap_target_cache before=cache;
        mutation=(unsigned int)change;pump();unchanged(&out);
        if(change==4){drain();assert(FM_FocusXpp_targetSnapshot(&out)&&begins==1&&out.lens.serial==2);continue;}
        if(change==5){assert(!memcmp(&cache,&before,sizeof cache));ui_mode=3;}
        if(change==6)available=1;
        assert(!FM_FocusXpp_targetSnapshot(&out));drain();assert(FM_FocusXpp_targetSnapshot(&out));
        assert(out.lens.context==frame.context&&out.lens.frame.context==frame.frame.context);
    }
    /* A callback drained in another mode does not latch a stale queued bit. */
    for(unsigned int mode=0;mode<=14;++mode){
        if(mode==3)continue;
        reset();memset(&out,0xa5,sizeof out);assert(!FM_FocusXpp_targetSnapshot(&out));
        struct snap_target_cache before=cache;ui_mode=(unsigned char)mode;pump();
        assert(!memcmp(&cache,&before,sizeof cache));
        assert(!FM_FocusXpp_targetSnapshot(&out));unchanged(&out);
        ui_mode=3;assert(!FM_FocusXpp_targetSnapshot(&out));drain();assert(FM_FocusXpp_targetSnapshot(&out));
    }
    reset();task=0x41;memset(&out,0xa5,sizeof out);
    assert(!FM_FocusXpp_targetSnapshot(&out)&&!begins&&!tail);unchanged(&out);
    task=1;assert(!FM_FocusXpp_targetSnapshot(0)&&!begins&&!tail);
    /* A post stock refused is sent again after the next event, and a full queue is asked again:
     * both resume the same partial job. */
    reset();transport_fail=1;memset(&out,0xa5,sizeof out);
    assert(!FM_FocusXpp_targetSnapshot(&out)&&begins==1&&!tail);unchanged(&out);
    drain();assert(!FM_FocusXpp_targetSnapshot(&out)&&begins==1&&!maps);
    transport_fail=0;posts_after_event();assert(tail-head==1);
    assert(!FM_FocusXpp_targetSnapshot(&out)&&begins==1&&tail-head==1);drain();assert(FM_FocusXpp_targetSnapshot(&out)&&begins==1);
    reset();for(int i=0;i<POST_SLOTS;++i)assert(!x70_menu_post(dummy));
    memset(&out,0xa5,sizeof out);assert(!FM_FocusXpp_targetSnapshot(&out)&&begins==1);unchanged(&out);
    drain();assert(dummies==POST_SLOTS);assert(!FM_FocusXpp_targetSnapshot(&out)&&begins==1);
    drain();assert(FM_FocusXpp_targetSnapshot(&out));
    /* A lens-task hint warms without any consumer/gesture request. */
    reset();task=0x41;
    struct snap_target_cache empty=cache;
    assert(!FM_FocusXpp_targetPrepare()&&!begins&&!maps&&tail-head==1);
    assert(!memcmp(&cache,&empty,sizeof cache));
    task=1;drain();assert(cache.ready&&begins==1&&maps==258);
    assert(FM_FocusXpp_targetSnapshot(&out)&&out.window.maximum==128);
    /* Bursts are bounded by the shared queue; validator continuations coalesce. */
    reset();task=0x41;
    for(unsigned int i=0;i<32;++i)assert(FM_FocusXpp_targetPrepare()==(i<POST_SLOTS?0:-16));
    assert(!begins&&!maps&&tail==POST_SLOTS);
    task=1;drain();assert(cache.ready&&begins==1&&maps==258);
    assert(!FM_FocusXpp_targetPrepare());drain();assert(begins==1&&maps==258);
    /* No private notification latch survives mode escape or transport refusal. */
    for(unsigned int mode=0;mode<=14;++mode){
        if(mode==3)continue;
        reset();task=0x41;ui_mode=(unsigned char)mode;
        assert(FM_FocusXpp_targetPrepare()==-1&&!tail&&!begins&&!maps);
        ui_mode=3;assert(!FM_FocusXpp_targetPrepare());
        task=1;ui_mode=(unsigned char)mode;drain();
        assert(!begins&&!maps&&!memcmp(&cache,&empty,sizeof cache));
        ui_mode=3;assert(!FM_FocusXpp_targetPrepare());drain();assert(cache.ready);
    }
    reset();task=0x41;transport_fail=1;
    assert(!FM_FocusXpp_targetPrepare()&&!tail&&!begins);
    transport_fail=0;posts_after_event();assert(tail==1);task=1;drain();assert(cache.ready&&begins==1);
    reset();available=0;assert(!FM_FocusXpp_targetPrepare());drain();
    assert(!begins&&!maps&&!cache.ready);available=1;
    assert(!FM_FocusXpp_targetPrepare());drain();assert(cache.ready);
    reset();mapping_fail=1;memset(&out,0xa5,sizeof out);
    assert(!FM_FocusXpp_targetSnapshot(&out));drain();unchanged(&out);assert(!cache.ready&&!cache.working);
    mapping_fail=0;warm(&out);assert(begins==2);
    reset();begin_fail=1;memset(&out,0xa5,sizeof out);
    assert(!FM_FocusXpp_targetSnapshot(&out)&&!tail);unchanged(&out);
    begin_fail=0;warm(&out);
    return 0;
}
''')
    executable=tmp_path/'cache-test'
    subprocess.run([cc,'-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
        '-fsanitize=address,undefined',
        '-Wno-int-to-pointer-cast','-I',str(tmp_path),*(f'-I{path}' for path in POST_INCLUDES),*LINK_FLAGS,str(driver),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
