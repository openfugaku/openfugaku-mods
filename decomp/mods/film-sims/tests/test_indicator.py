"""Execute the maintained canvas filter on the host, without firmware stubs."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[4]


from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

SOURCE = ROOT / 'decomp/mods/lib/films/picker/indicator.c'


class FilmIndicator(unittest.TestCase):
    def test_shooting_guards_catalog_refresh_and_packet_preservation(self):
        out = ROOT / 'decomp/mods/film-sims/out/tests/indicator'
        # Minimal surrounding ABI; the filter implementation itself is read
        # directly from the maintained source, never copied into the test.
        source = '\n'.join(line for line in SOURCE.read_text().splitlines()
                           if not line.startswith('#include'))
        header = '''
#include <assert.h>
#include <string.h>
#include <stdint.h>
#define READ(x) (x)
#define FM_STOCK_DISPLAY_FILTER(order, name)
#define FILM_MENU_COUNT 2
#define FILM_RECORD_WORDS 8
#define FILM_FIRST 14
#define FILM_RESOURCE_FIRST 0xde7
/* X70 film sprites a8..b1; the anchors are generate.py's X70 admission (below). */
#define FILM_INDICATOR_FILM_IDS { 0xff0000a8u, 0xff0000a9u, 0xff0000aau, 0xff0000abu, 0xff0000acu, 0xff0000adu, 0xff0000aeu, 0xff0000afu, 0xff0000b0u, 0xff0000b1u }
#define FILM_INDICATOR_FILM_COUNT 10
#define FILM_INDICATOR_ICON_X 32
#define FILM_INDICATOR_ICON_Y 7
/* X70 typed packet layout for the host check. */
#define FM_STOCK_DISPLAY_PACKET_TYPE_WORD 1
#define FM_STOCK_DISPLAY_PACKET_BYTES 0x5c
static unsigned int mode=3, task_selected=200;
#define FUJIMOD_NATIVE_MODE_ADDRESS ((uintptr_t)&mode)
#define FUJIMOD_NATIVE_REC_MODE 3u
#define FILM_NATIVE_VALUE_ADDRESS ((uintptr_t)&task_selected)
static struct { int active_1368; } menu_cursor;
struct FM_StockDisplayChain { int unused; };
/* The film_canvas_packet typed layout (fm_stock_display_packet.h), full 0x5c. */
struct overlay_canvas_packet {
 unsigned short type, unknown_02; unsigned int id; int value, style;
 short x,y; unsigned short unknown_14,unknown_16,width,height;
 short unknown_1c, unknown_1e;
 int horizontal_alignment, vertical_alignment; unsigned char tail[0x5c-0x28];
};
static unsigned int rows[2][16], *film_record_tables[]={rows[0],rows[1]};
static int row=1; static unsigned int icon=0xff000777;
static int film_catalog_index(unsigned int id) {return id==task_selected ? row : -1;}
static unsigned int film_catalog_icon(unsigned int index) {assert(index==(unsigned)row);return icon;}
static struct overlay_canvas_packet sent[4]; static unsigned int count;
static void FM_StockDisplay_next(void *p,const struct FM_StockDisplayChain *next)
{ (void)next; assert(count<4); sent[count++]=*(struct overlay_canvas_packet *)p; }
'''
        tests = '''
int main(void) {
 struct overlay_canvas_packet p={.id=0xff000051,.style=5,.width=30,.height=25,.x=139,.y=455}, before=p;
 film_indicator_packet(&p,0);
 assert(count==2 && sent[0].id==p.id && sent[1].id==icon);
 assert(sent[1].width==36 && sent[1].height==36);
 assert(sent[1].x==32 && sent[1].y==7 && !memcmp(&p,&before,sizeof p));
 // Playback and active menus must not acquire or suppress film artwork.
 for(int i=0;i<2;i++) {
  mode=i?3:4;menu_cursor.active_1368=i;count=0;film_indicator_packet(&p,0);
  assert(count==1 && !memcmp(&sent[0],&p,sizeof p));
 }
 mode=3;menu_cursor.active_1368=0;
 rows[1][8+3]=0xe00; p.id=0xe00;count=0;film_indicator_packet(&p,0);assert(count==0);
 p.id=0xe01;count=0;film_indicator_packet(&p,0);assert(count==1);
 // Reordering or refreshing the card catalog changes the very next render.
 row=0;icon=0xff000778;p.id=0xff000052;count=0;film_indicator_packet(&p,0);
 assert(count==2 && sent[1].id==icon);
 task_selected=0;count=0;film_indicator_packet(&p,0);assert(count==2);
 task_selected=200;row=-1;count=0;film_indicator_packet(&p,0);assert(count==1);
 row=0;icon=0;count=0;film_indicator_packet(&p,0);assert(count==1);
 // Every photometry variant at either position anchors the icon (AF-S: 0e1 at (118,439)).
 task_selected=200;row=1;icon=0xff000777;
 for(unsigned id=0xff00004f;id<=0xff0000e3;id++) {
  if(id>0xff000053 && id<0xff0000e1) continue;
  struct overlay_canvas_packet a={.id=id,.style=5,.width=30,.height=25,.x=118,.y=439};
  count=0;film_indicator_packet(&a,0);
  assert(count==2 && sent[0].id==id && sent[1].id==icon && sent[1].x==32 && sent[1].y==7);
 }
 // The same sprite elsewhere is not the anchor.
 {struct overlay_canvas_packet a={.id=0xff0000e1,.style=5,.x=10,.y=10};
  count=0;film_indicator_packet(&a,0);assert(count==1);}
 // A stock film sprite is replaced by the one icon.
 task_selected=3;row=2;icon=0xff000779;count=0;
 struct overlay_canvas_packet s={.id=0xff0000a8,.style=5,.x=682,.y=204};
 film_indicator_packet(&s,0);assert(count==0);
  s.id=0xff0000b2;s.x=682;count=0;film_indicator_packet(&s,0);assert(count==1);
 return 0;
}
'''
        from decomp.mods.lib.films.generate import indicator_admission
        anchors = indicator_admission('x70-110')['anchor']
        # The X-E2S camera drew 0xff0000e1 there with the focus switch on S.
        self.assertIn(0xff0000e1, anchors)
        header += ('#define FILM_INDICATOR_ANCHOR_IDS { ' + ', '.join(f'{v:#x}u' for v in anchors) + ' }\n'
                   f'#define FILM_INDICATOR_ANCHOR_COUNT {len(anchors)}\n')
        c = out / 'indicator.c'
        write_if_changed(c, header + source + tests)
        flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
        obj = HostObject(c, flags, optional_warnings=False)
        binary = HostBuilder(ROOT, cc='cc').build_check(HostLink('film-indicator', (obj,)))
        subprocess.run([str(binary)], check=True, capture_output=True)


if __name__ == '__main__':
    unittest.main()
