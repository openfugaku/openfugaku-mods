"""The X-Processor Pro focus distance reading: one coherent sample, published
once and refused as soon as the lens, the optics or the display differ. Host
fixtures stand for stock's lens service and display."""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]

DRIVER = r'''
#include <assert.h>
#include <string.h>
#include "x70_menu.h"
#include "xpp_osd_image.h"
#include "fm_focus_distance.h"
#include "fm_focus_scale.h"
#include "fm_focus_scale_units.h"
#include "fm_hyperfocal_xpp.h"
#include "output.h"
#include "target_cache.h"
#include "ui_state.h"
volatile unsigned char ui_mode=3,input_focus_mode,input_display_mode;
volatile unsigned short ui_c_rec_state=4;
static struct FM_FocusXppFrameSample frame={1,1,{40,1,0,25}};
static struct FM_hyperfocal_optics optics;
static unsigned int record,scalar=1500;
static unsigned char snapshot[4];
static struct FM_FocusXppOutput output;
static void (*posted[8])(void);
static unsigned int posts;
static int wants=1,ready=1,changes,ends,shown=1,refuse_post,moves,window=1;
int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *out){*out=frame;return 1;}
int FM_FocusXpp_targetSnapshot(struct FM_FocusXppTargetSample *out)
{if(!window)return 0;out->lens=frame;out->window=(struct FM_FocusXppReferenceWindow){0,100};return 1;}
int FM_FocusXpp_captureReference(const struct FM_FocusXppReferenceFrame *f,const struct FM_FocusXppReferenceWindow *w,int *target)
{(void)w;*target=f->position;if(moves){moves=0;++frame.serial;++frame.frame.position;}return 1;}
int FM_FocusScale_referenceToScalar(int target,unsigned int *out){(void)target;*out=scalar;return 1;}
int FM_hyperfocalReadOptics(struct FM_hyperfocal_optics *out){*out=optics;return 1;}
int FM_hyperfocalOpticsValid(const struct FM_hyperfocal_optics *o){return o->focal_tenths!=0;}
int FM_hyperfocalSameOptics(const struct FM_hyperfocal_optics *a,const struct FM_hyperfocal_optics *b)
{return a->focal_tenths==b->focal_tenths&&a->f_number_100==b->f_number_100&&a->lens_snapshot==b->lens_snapshot;}
int FM_FocusXpp_readOutput(struct FM_FocusXppOutput *out){*out=output;return 1;}
int FM_FocusXpp_mfElementShown(void){return shown;}
int x70_menu_rec_without_active_menu(void){return 1;}
int x70_menu_post(void (*callback)(void)){if(refuse_post)return -16;assert(posts<8);posted[posts++]=callback;return 0;}
static unsigned int painted_rotation;
struct ov48b_resource_object *xpp_osd_canvas_image_in_group(unsigned int g,int x,int y,const void *p,unsigned int w,
    unsigned int h,unsigned int s,unsigned int dw,unsigned int dh,enum xpp_osd_view_rotation r)
{assert(g==1);(void)x;(void)y;(void)p;(void)w;(void)h;(void)s;(void)dw;(void)dh;painted_rotation=(unsigned int)r;return 0;}
static void (*registered)(void);
int x70_screen_overlay_register(void (*draw)(void)){registered=draw;return 0;}
static struct FM_FocusDistance reading;static int got;
static void draw(void){got=FM_FocusDistance_read(&reading);}
static int wanted(void){return wants;}
static int changed(void){++changes;return ready;}
static void ended(void){++ends;}
static void pump(void){unsigned int n=posts;posts=0;for(unsigned int i=0;i<n;++i)posted[i]();}
static void settle(void){draw();pump();draw();assert(got);}
int main(void){
    struct FM_FocusDistanceView view;
    optics.record=&record;optics.lens_snapshot=output.snapshot=snapshot;
    optics.focal_tenths=230;optics.f_number_100=560;
    FM_FocusDistance_start(draw,wanted,changed,ended);assert(registered==draw);
    /* A drawing without a sample asks the UI task once, however often it runs. */
    draw();draw();assert(!got&&posts==1);pump();assert(changes==1);draw();
    assert(got&&reading.distance_mm==1500&&reading.focal_tenths==230&&reading.f_number_100==560&&reading.position==40);
    assert(!posts);
    /* A newer lens position, or other optics, is never shown with the old distance. */
    ++frame.serial;frame.frame.position=41;draw();assert(!got&&posts==1);pump();draw();assert(got&&reading.position==41);
    optics.f_number_100=800;draw();assert(!got);pump();draw();assert(got&&reading.f_number_100==800);
    /* The lens moved during the conversion: no sample, and the next drawing asks again. */
    ++frame.serial;moves=1;draw();pump();draw();assert(!got&&posts==1);pump();draw();assert(got);
    /* No conversion window, no usable optics, a user that is not ready, a full queue. */
    window=0;++frame.serial;draw();pump();draw();assert(!got);window=1;pump();draw();assert(got);
    optics.focal_tenths=0;draw();pump();draw();assert(!got);optics.focal_tenths=230;pump();draw();assert(got);
    ready=0;++frame.serial;draw();pump();draw();assert(!got);ready=1;pump();draw();assert(got);
    refuse_post=1;++frame.serial;draw();assert(!got&&!posts);refuse_post=0;settle();
    scalar=FM_FOCUS_SCALE_INFINITY;++frame.serial;settle();assert(reading.distance_mm==FM_FOCUS_DISTANCE_INFINITE);

    /* The place follows the output and how the camera is held. */
    assert(FM_FocusDistance_view(&view)&&view.center_x==360&&view.top==330);
    view.image(view.context,0,0,0,1,1,1);assert(painted_rotation==0);
    output.output=1;assert(FM_FocusDistance_view(&view)&&view.center_x==320&&view.top==350);
    output.rotation=90;assert(FM_FocusDistance_view(&view)&&view.center_x==240&&view.top==480);
    view.image(view.context,0,0,0,1,1,1);assert(painted_rotation==90);
    ++frame.serial;assert(!FM_FocusDistance_view(&view));

    /* Hidden: ended once, on the UI task, and not when it shows again meanwhile. */
    settle();ends=0;wants=0;draw();draw();assert(!got&&posts==1);wants=1;pump();assert(!ends);
    wants=0;draw();pump();assert(ends==1);draw();assert(!posts);

    for(int m=2;m<5;++m)for(int s=0;s<9;++s)for(int f=0;f<2;++f)for(int af=0;af<2;++af){
        ui_mode=(unsigned char)m;ui_c_rec_state=(unsigned short)s;input_focus_mode=(unsigned char)f;
        assert(FM_FocusDistance_shooting(af)==(m==3&&(s==4||s==5)&&(!f||af)));
    }
    input_focus_mode=0;assert(FM_FocusDistance_symbolsShown());shown=0;assert(!FM_FocusDistance_symbolsShown());
    input_focus_mode=1;assert(FM_FocusDistance_symbolsShown());input_display_mode=3;assert(!FM_FocusDistance_symbolsShown());
    return 0;
}
'''


def test_a_reading_is_one_coherent_sample_of_the_live_lens(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    (tmp_path / 'x70mod.h').write_text('#ifndef X70MOD_H\n#define X70MOD_H\n#define X70_SHARED\n#endif\n')
    (tmp_path / 'x70_menu.h').write_text('int x70_menu_post(void (*callback)(void));\n'
                                         'int x70_menu_rec_without_active_menu(void);\n')
    (tmp_path / 'x70_screen_overlay.h').write_text('int x70_screen_overlay_register(void (*draw)(void));\n')
    source, executable = tmp_path / 'driver.c', tmp_path / 'reading'
    source.write_text(DRIVER)
    includes = [tmp_path, PRESET, LIB / 'focus/include', LIB / 'focus/camera/preset-scale/include',
                LIB / 'hyperfocal/include', LIB / 'hyperfocal-distance/include', LIB / 'osd-image/include']
    subprocess.run([compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    *(part for path in includes for part in ('-I', str(path))),
                    str(PRESET / 'reading.c'), str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True, timeout=30)
