"""The X70's focus distance reading and its redraw check, on host fixtures."""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]

STOCK = r'''
#define FM_FOCUS_EXR2_SNAP_STOCK_H
#define X70_SHARED
#define READ(v) (*(volatile __typeof__(v) *)&(v))
struct input_fixture {unsigned int focus_mode,disp_mode;int super_resolution_zoom_step;};
extern struct input_fixture ui_input_settings;
int query_descriptor_style_enabled(void);
int overlay_input_low_flags_are_clear(void);
'''
HEADERS = {
    'native_state_target.h': '''#define FUJIMOD_NATIVE_FOCUS_ADDRESS (&ui_input_settings.focus_mode)
#define FUJIMOD_NATIVE_DISPLAY_ADDRESS (&ui_input_settings.disp_mode)
''',
    'fm_work.h': '''typedef void (*FM_Work)(void);
#define FM_PHASE_MAIN 2
#define FM_WORK_DEFINE(name,fn,phase) static const FM_Work name=fn
int FM_Work_schedule(const FM_Work *work);
int FM_Work_scheduleAfter(const FM_Work *work,unsigned int ms);
''',
    'x70_osd_image.h': '''void x70_osd_image(int x,int y,const void *pixels,unsigned int w,unsigned int h,unsigned int stride);
''',
    'x70_screen_overlay.h': 'int x70_screen_overlay_register(void (*draw)(void));\n',
}
DRIVER = r'''
#include <assert.h>
#include "stock.h"
#include "fm_work.h"
#include "fm_focus_distance.h"
#include "fm_focus_preset.h"
struct input_fixture ui_input_settings;
int snap_reversal_offset=21;
static int lens=-26,direction=1,style=1,wants=1,buffer=1,changes,ends,redraws,delay=-1;
static unsigned int number=800,mode=3,state=4;
static FM_Work queued;
static void (*registered)(void);
int FM_FocusPreset_position(void){return lens;}
unsigned int FM_FocusPreset_direction(void){return (unsigned int)direction;}
unsigned int FM_FocusPreset_uiMode(void){return mode;}
unsigned int FM_FocusPreset_recState(void){return state;}
void FM_FocusPreset_redraw(void){++redraws;}
unsigned int FM_hyperfocalFNumber(void){return number;}
int FM_Work_schedule(const FM_Work *work){assert(!queued);queued=*work;delay=0;return 1;}
int FM_Work_scheduleAfter(const FM_Work *work,unsigned int ms){queued=*work;delay=(int)ms;return 1;}
int query_descriptor_style_enabled(void){return style;}
int overlay_input_low_flags_are_clear(void){return 1;}
void x70_osd_image(int x,int y,const void *p,unsigned int w,unsigned int h,unsigned int s){(void)x;(void)y;(void)p;(void)w;(void)h;(void)s;}
int x70_screen_overlay_register(void (*draw)(void)){registered=draw;return 0;}
static struct FM_FocusDistance reading;
static void draw(void){(void)FM_FocusDistance_read(&reading);}
static int wanted(void){return wants;}
static int changed(void){++changes;return buffer;}
static void ended(void){++ends;}
static void tick(void){FM_Work run=queued;assert(run);queued=0;run();}
int main(void){
    unsigned int before,after;
    FM_FocusDistance_start(draw,wanted,changed,ended);
    assert(registered==draw);
    /* The first drawing starts the check; the first check gets the reader ready and draws again. */
    registered();
    assert(reading.position==-26&&reading.distance_mm==1001&&reading.focal_tenths==185&&reading.f_number_100==800);
    assert(queued&&delay==0);tick();assert(changes==1&&redraws==1&&delay==250);
    registered();tick();assert(changes==1&&redraws==1);
    /* A lens move, an aperture change and a digital crop each draw again, until one is drawn. */
    lens=-57;tick();tick();assert(changes==3&&redraws==3);registered();tick();assert(redraws==3);
    number=1600;tick();assert(redraws==4);registered();
    ui_input_settings.super_resolution_zoom_step=1;tick();assert(redraws==5);registered();
    FM_FocusDistance_enlargement(&before,&after);assert(before==28&&after==35);
    /* The backlash step after a move toward near is not part of the distance. */
    direction=0;lens=-57+21;tick();assert(redraws==5);registered();assert(reading.position==-57);
    FM_FocusDistance_drawAgain();tick();assert(redraws==6);tick();assert(redraws==6);
    /* Not ready: asked again without drawing. */
    buffer=0;changes=0;FM_FocusDistance_drawAgain();tick();tick();assert(changes==2&&redraws==6);
    buffer=1;tick();assert(changes==3&&redraws==7);
    /* Nobody wants it: ended once and no check until the next drawing. */
    wants=0;tick();assert(ends==1&&!queued);registered();assert(!queued);
    wants=1;registered();assert(queued);tick();assert(changes==4&&redraws==8);
    /* Infinity. */
    direction=1;lens=-119;registered();assert(reading.distance_mm==FM_FOCUS_DISTANCE_INFINITE);

    for(mode=0;mode<6;++mode)for(state=0;state<9;++state)for(int focus=0;focus<2;++focus)for(int af=0;af<2;++af){
        ui_input_settings.focus_mode=(unsigned int)focus;
        assert(FM_FocusDistance_shooting(af)==(mode==3&&(state==4||state==5)&&(!focus||af)));
    }
    ui_input_settings.focus_mode=0;style=0;assert(!FM_FocusDistance_symbolsShown());
    ui_input_settings.focus_mode=1;assert(FM_FocusDistance_symbolsShown());
    ui_input_settings.disp_mode=3;assert(!FM_FocusDistance_symbolsShown());
    ui_input_settings.disp_mode=8;assert(FM_FocusDistance_symbolsShown());
    return 0;
}
'''


def test_the_reading_follows_the_lens_while_it_is_wanted(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    (tmp_path / 'stock.h').write_text('#ifndef STOCK_FIXTURE\n#define STOCK_FIXTURE\n' + STOCK + '#endif\n')
    for name, text in HEADERS.items():
        (tmp_path / name).write_text(f'#ifndef FIXTURE_{name[:-2]}\n#define FIXTURE_{name[:-2]}\n{text}#endif\n')
    source, executable = tmp_path / 'driver.c', tmp_path / 'reading'
    source.write_text(DRIVER)
    subprocess.run([compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-include', str(tmp_path / 'stock.h'),
                    '-I', str(tmp_path), '-I', str(LIB / 'focus/include'), '-I', str(LIB / 'hyperfocal/include'),
                    '-I', str(LIB / 'hyperfocal-distance/include'),
                    str(PRESET / 'reading.c'), str(PRESET / 'fixed_lens.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True, timeout=30)
