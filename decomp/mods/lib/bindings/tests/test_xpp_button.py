"""Host checks of the XPP button lifetime and provider event contract."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
from pathlib import Path
import shutil
import subprocess

import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())


def test_button_lifetime_delivers_phases_and_owns_unavailable_presses(tmp_path):
    settings_output = settings_generated()
    source=Path(__file__).resolve().parents[1]/'xpp'
    driver=tmp_path/'driver.c'
    driver.write_text(r'''
#include <assert.h>
#include "button.h"
static int allowed=1, claimed=1, calls, armed, arm_error, double_taps;
static enum x70_trigger_phase phases[16];
static unsigned int phase_count, press_count;
static int permitted(void) { return allowed; }
static void invoke(void) { ++calls; }
static void phase(enum x70_trigger_phase value, unsigned int key) {
    assert(key==8227 && phase_count<16);
    phases[phase_count++]=value;
    if(value==X70_TRIGGER_PRESS && ++press_count==2) ++double_taps;
}
static int claims(void) { return claimed; }
static int arm(void) { ++armed; return arm_error; }
static const struct xpp_binding_trigger simple={.permitted=permitted,.invoke=invoke};
static const struct xpp_binding_trigger phased={.permitted=permitted,.invoke=invoke,.phase=phase};
static const struct xpp_binding_trigger held={.permitted=permitted,.invoke=invoke,.phase=phase,.hold=1};
static const struct xpp_binding_trigger claiming={.permitted=permitted,.invoke=invoke,.phase=phase,.hold=1,.claims=claims};
int main(void) {
    struct xpp_binding_button button={0};
    /* A missing provider, DEFAULT, and out-of-context input pass to stock. */
    assert(!xpp_binding_button_event(&button,8227,0,1,1,0,arm));
    assert(!xpp_binding_button_event(&button,8227,0,1,0,&simple,arm));
    assert(!xpp_binding_button_event(&button,8227,0x40,1,1,&simple,arm));

    /* One-shot providers invoke at press and own their release across reassignment. */
    assert(xpp_binding_button_event(&button,8227,0,1,1,&simple,arm));
    assert(calls==1);
    assert(xpp_binding_button_event(&button,8227,0x400,1,1,&simple,arm));
    assert(xpp_binding_button_event(&button,8227,0x80,0,0,0,arm));
    assert(calls==1 && !button.lifetime.held);
    assert(!xpp_binding_button_event(&button,8227,0x80,0,0,0,arm));

    /* A button that sends its release keeps its press until then. */
    assert(xpp_binding_button_event(&button,8227,0,1,1,&simple,arm));
    assert(xpp_binding_button_event(&button,8227,0,1,1,&simple,arm));
    assert(calls==2);
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&simple,arm) && !button.lifetime.held);

    /* A press-only button runs a function with a hold once per press: no phase, no timer. */
    calls=0;
    assert(xpp_binding_button_press_only(0,1,&held) && calls==1);
    assert(xpp_binding_button_press_only(0x400,1,&held) && calls==1);
    assert(xpp_binding_button_press_only(0,1,&held) && calls==2);
    assert(!phase_count && !armed);
    /* Stock keeps the press outside shooting, without a function, or when the function leaves it. */
    assert(!xpp_binding_button_press_only(0,0,&held) && !xpp_binding_button_press_only(0,1,0));
    claimed=0;
    assert(!xpp_binding_button_press_only(0,1,&claiming) && calls==2);
    claimed=1;
    assert(xpp_binding_button_press_only(0,1,&claiming) && calls==3);
    /* A refused function takes the press and does nothing. */
    allowed=0;
    assert(xpp_binding_button_press_only(0,1,&held) && calls==3);
    allowed=1; calls=1;

    /* A phase provider gets two full taps and can recognize a double tap. */
    assert(xpp_binding_button_event(&button,8227,0,1,1,&phased,arm));
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&phased,arm));
    assert(xpp_binding_button_event(&button,8227,0,1,1,&phased,arm));
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&phased,arm));
    assert(phase_count==4 && double_taps==1);
    assert(phases[0]==X70_TRIGGER_PRESS && phases[1]==X70_TRIGGER_RELEASE);
    assert(phases[2]==X70_TRIGGER_PRESS && phases[3]==X70_TRIGGER_RELEASE);

    /* The shared timer path delivers HOLD once before RELEASE. */
    phase_count=0; press_count=0;
    assert(xpp_binding_button_event(&button,8227,0,1,1,&held,arm));
    assert(armed==1 && phase_count==1 && phases[0]==X70_TRIGGER_PRESS);
    assert(xpp_binding_button_due(&button));
    xpp_binding_button_notify(&button,1);
    xpp_binding_button_notify(&button,1);
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&held,arm));
    assert(phase_count==3 && phases[1]==X70_TRIGGER_HOLD && phases[2]==X70_TRIGGER_RELEASE);

    /* Context loss cancels once; the later physical release is still owned. */
    phase_count=0;
    assert(xpp_binding_button_event(&button,8227,0,1,1,&phased,arm));
    xpp_binding_button_cancel(&button);
    xpp_binding_button_cancel(&button);
    assert(phase_count==2 && phases[1]==X70_TRIGGER_CANCEL);
    assert(xpp_binding_button_event(&button,8227,0x80,0,0,0,arm));
    assert(phase_count==2);

    /* Permission and timer failures consume their pair without action phases. */
    phase_count=0; allowed=0;
    assert(xpp_binding_button_event(&button,8227,0,1,1,&phased,arm));
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&phased,arm));
    assert(phase_count==0);
    allowed=1; arm_error=-5;
    assert(xpp_binding_button_event(&button,8227,0,1,1,&held,arm));
    assert(xpp_binding_button_event(&button,8227,0x80,1,1,&held,arm));
    assert(phase_count==0 && calls==1);
    /* The paired Q key uses the same backend event contract. */
    {
        struct xpp_binding_button q_button={0};
        assert(xpp_binding_button_event(&q_button,42,0,1,1,&simple,arm));
        assert(calls==2);
        assert(xpp_binding_button_event(&q_button,42,0x80,1,1,&simple,arm));
        assert(calls==2);
    }
    return 0;
}
''')
    compiler=shutil.which('cc')
    if compiler is None:
        pytest.skip('needs host C compiler')
    executable=tmp_path/'driver'
    subprocess.run([compiler,'-std=c11','-Wall','-Wextra','-Werror',
        '-I',str(source),'-I',str(source.parents[2]/'include'),
        '-I',str(settings_output),
        '-I',str(source.parents[1]/'resources/include'),
        str(source/'button.c'),str(driver),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
