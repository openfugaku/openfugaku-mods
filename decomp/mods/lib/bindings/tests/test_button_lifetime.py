"""UI ownership scenarios shared by X70 and XPP, with explicit timer transports."""
from pathlib import Path
import shutil
import subprocess

import pytest

from decomp.mods.lib.settings.host_inputs import request as settings_generated
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


def compile_run(root, sources, driver, headers=None):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('needs host C compiler')
    for name, contents in (headers or {}).items():
        (root / name).write_text(contents)
    (root / 'driver.c').write_text(driver)
    includes = (root, LIB / 'xpp', LIB / 'include', LIB.parents[1] / 'include', settings_generated())
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                    for source in (*sources, root / 'driver.c'))
    executable = HostBuilder(ROOT, cc=compiler).build_check(HostLink('binding-button-lifetime', objects))
    subprocess.run([str(executable)], check=True)


def test_xpp_phases_deadline_cancellation_assignment_and_timer_failure(tmp_path):
    compile_run(tmp_path, [LIB / 'xpp/button.c'], r'''
#include <assert.h>
#include "button.h"
static int allowed=1, armed, failure, count, other_count;
static enum x70_trigger_phase events[32];
static int permitted(void) { return allowed; }
static void tap(void) { assert(0 && "phased physical event must not call one-shot tap"); }
static int arm(void) { ++armed; return failure; }
static void event(enum x70_trigger_phase phase, unsigned int key) {
    assert(key==42 && count < 32); events[count++]=phase;
}
static void other(enum x70_trigger_phase phase, unsigned int key) {
    (void)phase; (void)key; ++other_count;
}
static const struct xpp_binding_trigger trigger={.permitted=permitted,.invoke=tap,.phase=event,.hold=1};
static const struct xpp_binding_trigger replacement={.permitted=permitted,.invoke=tap,.phase=other,.hold=1};
#define KEY 42
static int input(struct xpp_binding_button *b, unsigned int phase, int context,
                 const struct xpp_binding_trigger *t) {
    return xpp_binding_button_event(b, KEY, phase, t!=0, context, t, arm);
}
int main(void) {
    struct xpp_binding_button b={0};
    /* Short release remains owned by the action that received the press. */
    assert(input(&b,0,1,&trigger)); assert(count==1 && events[0]==X70_TRIGGER_PRESS);
    assert(input(&b,0x40,1,&replacement)); assert(count==1);
    assert(input(&b,0x80,1,&replacement));
    assert(count==2 && events[1]==X70_TRIGGER_RELEASE && !other_count);
    assert(!xpp_binding_button_due(&b)); /* released timer still retires its generation */
    /* Timer callback only publishes a deadline; callbacks wait for UI delivery. */
    count=0; assert(input(&b,0,1,&trigger));
    assert(xpp_binding_button_due(&b)); assert(count==1);
    xpp_binding_button_notify(&b,1); xpp_binding_button_notify(&b,1);
    assert(count==2 && events[1]==X70_TRIGGER_HOLD);
    assert(input(&b,0x80,1,0)); assert(count==3 && events[2]==X70_TRIGGER_RELEASE);
    /* Deadline before release, queued notification after release. */
    count=0; assert(input(&b,0,1,&trigger)); assert(xpp_binding_button_due(&b));
    assert(input(&b,0x80,1,0)); xpp_binding_button_notify(&b,1);
    assert(count==3 && events[1]==X70_TRIGGER_HOLD && events[2]==X70_TRIGGER_RELEASE);
    /* Context loss cancels once and never leaks the paired release to stock. */
    count=0; assert(input(&b,0,1,&trigger));
    xpp_binding_button_cancel(&b); xpp_binding_button_cancel(&b);
    assert(count==2 && events[1]==X70_TRIGGER_CANCEL);
    assert(input(&b,0x80,0,0)); assert(count==2);
    assert(!xpp_binding_button_due(&b));
    /* An old timer cannot turn the next press into a hold. */
    count=0; assert(input(&b,0,1,&trigger)); assert(input(&b,0x80,1,&trigger));
    assert(input(&b,0,1,&trigger)); assert(!xpp_binding_button_due(&b));
    xpp_binding_button_notify(&b,1); assert(count==3);
    assert(xpp_binding_button_due(&b)); xpp_binding_button_notify(&b,1);
    assert(count==4 && events[3]==X70_TRIGGER_HOLD);
    assert(input(&b,0x80,1,&trigger));
    /* Permission and timer failures own the pair but emit no action phase. */
    count=0; allowed=0; { int before=armed;
      assert(input(&b,0,1,&trigger)); assert(armed==before);
      assert(input(&b,0x80,1,0)); assert(!count);
    }
    allowed=1; failure=-5;
    assert(input(&b,0,1,&trigger)); assert(input(&b,0x80,1,0)); assert(!count);
    return 0;
}
''')


def test_x70_adapter_delivers_the_same_lifetime_through_its_event_transport(tmp_path):
    headers = {
        'api.h': '#define X70_SHARED\n#define READ(x) (x)\n#define WRITE(x,v) ((x)=(v))\nint ui_send_event(unsigned int,unsigned int);\n',
        'x70_menu.h': '#define X70_MENU_KEY_RELEASE 0x80u\n',
        'fujimod_actions.h': 'struct fujimod_action;\n',
        'bindings_catalog.h': '#define FUJIMOD_CONTROL_COUNT 1\n#define FUJIMOD_CONTROL_QUICK 0\n#define FUJIMOD_CONTROL_FIELDS(X) X(QUICK,quick)\n',
        'x70_qfn.h': f'''#pragma once
#include "{LIB.parent / 'resources/include/x70_trigger.h'}"
#define X70_QFN_BUTTONS 8
struct setting {{void *context; int (*row_status)(void *);}};
struct x70_qfn_binding {{const char *name; struct setting *setting; void (*trigger_phase)(void *,enum x70_trigger_phase,unsigned int); int trigger_hold;}};
''',
        'x70_lifetime.h': '''struct x70_timer {int unused;};
#define X70_TIMER_ONESHOT 0x10f
int x70_timer_start(struct x70_timer *,unsigned int,unsigned int,void (*)(void));
''',
    }
    compile_run(tmp_path, [LIB / 'core/buttons.c'], r'''
#include <assert.h>
#include "x70_qfn.h"
#include "x70_lifetime.h"
#include "fujimod_actions.h"
#include "fm_control_hold.h"
extern int bindings_button_start(unsigned int,unsigned int,const struct x70_qfn_binding *);
extern int bindings_button_event(unsigned int,unsigned int,unsigned int,int);
volatile int fujimod_binding_actions_applied;
static int count, status, denied, posts, post_failure;
static unsigned int operation;
static void (*deadline)(void);
static enum x70_trigger_phase events[16];
int ui_send_event(unsigned int key,unsigned int op) {assert(key==42); operation=op; ++posts;return post_failure;}
int x70_timer_start(struct x70_timer *t,unsigned int id,unsigned int ms,void (*callback)(void)) {
    (void)t;assert(id==X70_TIMER_ONESHOT && ms==400);deadline=callback;return status;
}
static int row_status(void *context) {(void)context;return denied?2:0;}
static void phase(void *context,enum x70_trigger_phase p,unsigned int key) {
    assert(context==(void *)123 && key==42);events[count++]=p;
}
static void held_phase(enum x70_trigger_phase p,unsigned int key) {phase((void *)123,p,key);}
int main(void) {
    struct setting setting={(void *)123,row_status};
    struct x70_qfn_binding action={"other",&setting,phase,1};
    struct x70_qfn_binding declared={"snap",&setting,0,0};
    struct FM_ControlHold hold={.action="snap",.phase=held_phase};
    const struct x70_qfn_binding *choice=&action;
    assert(bindings_button_start(0,42,choice));assert(count==1 && events[0]==X70_TRIGGER_PRESS);
    deadline();assert(posts==1 && count==1);
    assert(bindings_button_event(42,operation,0,1));
    assert(count==2 && events[1]==X70_TRIGGER_HOLD);
    assert(bindings_button_event(42,operation,0,1));assert(count==2);
    assert(bindings_button_event(42,0,0x80,1));assert(events[2]==X70_TRIGGER_RELEASE);
    /* UI queue refusal still honors the timer deadline at release. */
    count=0;post_failure=-5;assert(bindings_button_start(0,42,choice));deadline();
    assert(bindings_button_event(42,0,0x80,1));
    assert(count==3 && events[1]==X70_TRIGGER_HOLD && events[2]==X70_TRIGGER_RELEASE);
    count=0;assert(bindings_button_start(0,42,choice));
    assert(!bindings_button_event(99,0,0,0));assert(count==2 && events[1]==X70_TRIGGER_CANCEL);
    assert(bindings_button_event(42,0,0x80,0));assert(count==2);deadline();
    count=0;denied=1;assert(bindings_button_start(0,42,choice));
    assert(bindings_button_event(42,0,0x80,1));assert(!count);
    denied=0;status=-5;assert(bindings_button_start(0,42,choice));
    assert(bindings_button_event(42,0,0x80,1));assert(!count);
    /* A declared action gets the same lifetime once its mod registers a hold. */
    status=0;post_failure=0;assert(!bindings_button_start(0,42,&declared));
    FM_ControlHold_register(&hold);
    assert(bindings_button_start(0,42,&declared));assert(count==1 && events[0]==X70_TRIGGER_PRESS);
    deadline();assert(bindings_button_event(42,operation,0,1));assert(count==2 && events[1]==X70_TRIGGER_HOLD);
    assert(bindings_button_event(42,0,0x80,1));assert(count==3 && events[2]==X70_TRIGGER_RELEASE);
    denied=1;count=0;assert(bindings_button_start(0,42,&declared));
    assert(bindings_button_event(42,0,0x80,1));assert(!count);
    return 0;
}
''', headers)
