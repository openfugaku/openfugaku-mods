"""Shared renderer with real assets/glyph code and explicit OSD/body sinks.

Host queues establish rendering decisions, not firmware ABI or published pixels.
"""
import json
from pathlib import Path
import shutil
import subprocess

import pytest
from decomp.tools import modassets

MOD=Path(__file__).resolve().parents[1]
LIB=MOD.parents[2]
ROOT=LIB.parents[2]

SHIM=r'''
#ifndef PRESET_MARK_HOST
#define PRESET_MARK_HOST
#define X70MOD_H
#define X70_SHARED
#define X70_DATA_REGION_ZERO(name)
#define X70_DATA_REGION_BULK(name)
#endif
'''


def compile_host(tmp_path,sources,driver,extra=()):
    cc=shutil.which('cc')
    if not cc:pytest.skip('needs host C compiler')
    (tmp_path/'stock.h').write_text(SHIM)
    path=tmp_path/'driver.c';path.write_text(driver)
    exe=tmp_path/'graphics'
    subprocess.run([cc,'-std=gnu11','-O2','-Wall','-Wextra','-Werror','-include',str(tmp_path/'stock.h'),
        '-I',str(tmp_path),'-I',str(LIB/'focus/include'),'-I',str(ROOT/'decomp/mods/include'),
        '-I',str(ROOT/'decomp/mods/lib/osd-image/include'),'-I',str(ROOT/'decomp/mods/lib/menu/include'),'-I',str(ROOT/'decomp/mods/lib/menu-kind/include'),
        *extra,*(str(p) for p in sources),str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)


@pytest.mark.parametrize("backend", ["arm32", "xpp"])
def test_shared_badge_uses_body_labels_markers_and_visibility_without_x70_tables(tmp_path, backend):
    generated=modassets.c_sources(modassets.build(MOD,bitmaps_only=True,backend=backend))
    for name,text in generated.items():(tmp_path/name).write_text(text)
    osd = ROOT / 'decomp/mods/lib/osd-image'
    sources = [MOD/'preset_mark.c', tmp_path/'snap_assets.c', osd/'text.c', osd/'glyph.c']
    flags = ('-DXPP_TARGET',) if backend == "xpp" else ()
    # The three tinted sheets the mask replaced, for the labels' pixels.
    shutil.copytree(MOD/'assets', tmp_path/'legacy/assets')
    (tmp_path/'legacy/assets.json').write_text(json.dumps({"prefix": "legacy_snap", "images": [
        {"name": f"font_{name}", "file": "assets/glyphs.png", "tint": tint, "external": True}
        for name, tint in (("cyan", "#70c4f5"), ("ink", "#0e1820"), ("white", "#fafafa"))]}))
    for name, text in modassets.c_sources(modassets.build(tmp_path/'legacy', bitmaps_only=True)).items():
        (tmp_path/name).write_text(text)
    sources.append(tmp_path/'legacy_snap_assets.c')
    driver=r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "stock.h"
#include "fm_focus_preset.h"
#include "fm_focus_preset_mark.h"
#include "fm_focus_preset_view.h"
#include "snap_assets.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "legacy_snap_assets.h"
extern unsigned char FM_snap_font_pixels[sizeof snap_font_mask * 4];
extern int snap_icon_x,snap_icon_y,snap_label_x,snap_label_y,snap_label_pad,snap_border;
extern void snap_draw(void);
int snap_badge_x=84,snap_badge_y=372,snap_badge_h=26,snap_triangle_y=430;
unsigned int snap_hyperfocal,snap_hyperfocal_once;
/* The mod's answer: what to show now. */
static unsigned int state,wanted=1,asked;static const char *fixed;
static int mode=3,visible=1,ready=1,text_ready=1,marker=456,visits,view_ready=1,change_selection,caption_kind;
struct event {int image,x,y;unsigned int width,height;};
static struct event events[32];static unsigned int count;
unsigned int FM_FocusPreset_uiMode(void){return mode;}
int FM_FocusPreset_overlayVisible(void){++visits;return visible;}
static void paint(void *context,int x,int y,const void *pixels,unsigned int w,unsigned int h,unsigned int stride){
    assert(context==&view_ready);x70_osd_image(x,y,pixels,w,h,stride);
}
int FM_FocusPreset_graphicsView(struct FM_FocusPresetView *view,int target,int want_marker,int hyperfocal){
    assert(hyperfocal==caption_kind);
    if(change_selection==2)snap_hyperfocal^=1;
    if(!view_ready)return 0;
    if(want_marker)assert(target==12345);
    view->image=paint;view->context=&view_ready;
    view->badge_x=snap_badge_x;view->badge_y=snap_badge_y;
    view->triangle_x=want_marker?marker:0;view->triangle_y=snap_triangle_y;return 1;
}
static int mark(struct FM_FocusPresetMark *out){
    ++asked;if(!wanted||!ready)return 0;
    out->state=state;out->label=fixed;out->hyperfocal=!!snap_hyperfocal;
    out->target=12345;if(change_selection==1)snap_hyperfocal^=1;return 1;
}
const char *FM_FocusPreset_targetText(int target,int hyperfocal,char *out){(void)out;assert(target==12345);caption_kind=hyperfocal;return text_ready?"1.5m":0;}
int x70_screen_overlay_register(void (*fn)(void)){assert(fn==snap_draw);return 0;}
void x70_osd_image(int x,int y,const void *pixels,unsigned int w,unsigned int h,unsigned int stride){
    int asset=-1;(void)stride;uintptr_t pointer=(uintptr_t)pixels;
    uintptr_t font_start = (uintptr_t)FM_snap_font_pixels;
    if (pointer >= font_start && pointer < font_start + sizeof FM_snap_font_pixels) {
        unsigned int kind = state;
        const struct x70mod_image *legacy = &legacy_snap_assets[
            kind == FM_FocusPresetMark_ARMED ? LEGACY_SNAP_FONT_CYAN :
            kind == FM_FocusPresetMark_FIRED ? LEGACY_SNAP_FONT_INK : LEGACY_SNAP_FONT_WHITE];
        assert(stride == legacy->stride && h == legacy->height);
        unsigned int offset = pointer - font_start;
        for (unsigned int row = 0; row < h; ++row)
            assert(!memcmp(legacy->pixels + offset + row * stride * 4,
                           (const unsigned char *)pixels + row * stride * 4, w * 4));
        asset = SNAP_ASSET_COUNT;
    }
    for(int i=0;i<SNAP_ASSET_COUNT;++i){
        uintptr_t first=(uintptr_t)snap_assets[i].pixels;
        unsigned int size=4*snap_assets[i].width*snap_assets[i].height;
        if(pointer>=first&&pointer<first+size){asset=i;break;}
    }
    assert(asset>=0&&count<32);events[count++]=(struct event){asset,x,y,w,h};
}
int main(void){
    FM_FocusPresetMark_start(mark);
    for(unsigned int kind=0;kind<3;++kind){
        state=kind;
        count=0;snap_draw();assert(count==(kind?7:11));
        assert(events[0].image==(kind==1?SNAP_ROW_CYAN:kind==2?SNAP_ROW_RED:SNAP_ROW_DARK));
        assert(events[0].x==84&&events[0].y==372&&events[0].width==73&&events[0].height==26);
        assert(events[kind?1:5].image==(kind==1?SNAP_ICON_INK:kind==2?SNAP_ICON_WHITE:SNAP_ICON_CYAN));
        struct event tri=events[count-1];
        assert(tri.image==(kind==1?SNAP_TRI_FILLED:SNAP_TRI_HOLLOW));
        assert(tri.x==456-snap_assets[tri.image].width/2&&tri.y==430);
    }
    for(change_selection=1;change_selection<=2;++change_selection){
        snap_hyperfocal=0;count=0;snap_draw();assert(!count&&caption_kind==0);
    }
    change_selection=0;snap_hyperfocal=0;
    state=FM_FocusPresetMark_ARMED;
    snap_border=0;count=0;snap_draw();assert(count==7);
    snap_border=-1;count=0;snap_draw();assert(count==7);
    snap_border=100;count=0;snap_draw();assert(count==9);snap_border=2;
    snap_badge_h=0;count=0;snap_draw();assert(!count);snap_badge_h=26;
    snap_label_x=160;count=0;snap_draw();assert(!count);snap_label_x=30;
    state=FM_FocusPresetMark_BLOCKED;
    view_ready=0;count=0;snap_draw();assert(!count);view_ready=1;
    marker=0;count=0;snap_draw();assert(count==6);
    ready=0;count=0;snap_draw();assert(!count);ready=1;
    text_ready=0;count=0;snap_draw();assert(!count);text_ready=1;
    visible=0;count=0;snap_draw();assert(!count);visible=1;
    wanted=0;count=0;snap_draw();assert(!count);wanted=1;
    /* The mod's own words: no target, so no triangle. */
    fixed="1m";marker=456;count=0;snap_draw();assert(count==4&&events[count-1].image==SNAP_ASSET_COUNT);fixed=0;
    for(mode=0;mode<14;++mode){if(mode==3)continue;
        unsigned int before=asked;int calls=visits;
        count=0;snap_draw();assert(!count&&asked==before&&visits==calls);
    }
    return 0;
}
'''
    compile_host(tmp_path, sources, driver, flags)
