"""Execute the EXR II corner filter on the host."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[7]

from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

PART = ROOT / 'decomp/mods/lib/stock-display/exr2/corners'
SOURCE = PART / 'arch/arm32'
STOCK_DISPLAY = PART.parents[1]
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror')

HEADER = '''
#include <assert.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "corners.h"
#include <target/fm_stock_display_packet.h>
#define FM_STOCK_DISPLAY_FILTER(order, name)
#define X70_SHARED
typedef bool (*FM_StockDisplayCornersWanted)(void);
static bool phone = true;
static bool wanted(void) { return phone; }
enum { FM_CAMERA_STATE_MODE = 1, FM_CAMERA_STATE_REC = 1, FM_CAMERA_STATE_PLAYBACK };
typedef struct { struct { unsigned char mode; } values; unsigned int valid; } FM_CameraStateSample;
static unsigned char mode = FM_CAMERA_STATE_REC;
static FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{ return (FM_CameraStateSample){{mode}, required}; }
static int menu_active;
static int x70_menu_cursor_active(void) { return menu_active; }
static int display_width = 720;
int ov48b_display_width(void) { return display_width; }
struct FM_StockDisplayChain { int unused; };
'''

HELPERS = '''
_Static_assert(sizeof(struct packet) == FM_STOCK_DISPLAY_PACKET_BYTES, "packet size");
_Static_assert(offsetof(struct packet, x) == FM_STOCK_DISPLAY_PACKET_POSITION, "packet position");
_Static_assert(offsetof(struct packet, width) == FM_STOCK_DISPLAY_PACKET_SIZE, "packet size words");
static void corner_filter(void *data, const struct FM_StockDisplayChain *next);
static struct packet sent[4]; static unsigned int count;
static void FM_StockDisplay_next(void *p, const struct FM_StockDisplayChain *next)
{ (void)next; assert(count < 4); sent[count++] = *(struct packet *)p; }
static struct packet run(struct packet p)
{
 struct packet before = p;
 count = 0; corner_filter(&p, 0);
 assert(count == 1 && !memcmp(&p, &before, sizeof p));
 return sent[0];
}
static void unchanged(struct packet p)
{
 struct packet q = run(p);
 assert(!memcmp(&q, &p, sizeof p));
}
static void moved(struct packet p, int x, int y)
{
 struct packet q = run(p);
 assert(q.x == x && q.y == y);
 q.x = p.x; q.y = p.y;
 assert(!memcmp(&q, &p, sizeof p));   /* artwork, size, palette unchanged */
}
'''

TYPED = '''
struct packet {
 unsigned short type, unknown_02; unsigned int id; int value, style;
 short x, y; unsigned short unknown_14, unknown_16, width, height;
 int horizontal_alignment, vertical_alignment; unsigned int palette;
 unsigned char tail[0x5c - 0x28];
};
'''
UNTYPED = '''
struct packet {
 unsigned int id, style, value;
 short x, y; unsigned short unknown_10, unknown_12, width, height;
 unsigned char tail[0x70 - 0x18];
};
'''

X70 = r'''
int main(void) {
 FM_StockDisplay_cornersMove(wanted);
 struct packet battery = {.id = 0xff000075, .style = 5, .x = 609, .y = 444,
  .width = 30, .height = 14, .palette = 7};
 struct packet film = {.id = 0xff00042a, .style = 5, .x = 32, .y = 7,
  .width = 36, .height = 36, .palette = 9};
 struct packet focal = film; focal.id = 0xff000022; focal.x = 70;
 for (unsigned int id = 0xff000075; id <= 0xff00007a; ++id) {
  battery.id = id; moved(battery, 685, 18);
 }
 moved(film, 682, 433);
 moved(focal, 682, 395);
 assert(FM_StockDisplay_cornerMoves[CORNER_BATTERY] == 6 && FM_StockDisplay_cornerMoves[CORNER_FILM] == 1 &&
        FM_StockDisplay_cornerMoves[CORNER_FOCAL_LENGTH] == 1);
 /* The type is a halfword, and the battery matches by sprite and place. */
 struct packet same = battery; same.unknown_02 = 1; moved(same, 685, 18);
 /* Same sprite elsewhere (INFO display, HDMI) or another sprite there. */
 battery.id = 0xff000075; battery.x = 640; battery.y = 30; unchanged(battery);
 battery.x = 605; battery.y = 453; unchanged(battery);
 battery.x = 609; battery.y = 444; battery.id = 0xff000074; unchanged(battery);
 battery.id = 0xff00007b; unchanged(battery);
 struct packet other = film; other.width = 24; unchanged(other);
 other = film; other.x = 33; unchanged(other);
 other = film; other.id = 0; unchanged(other);
 battery.id = 0xff000075;
 /* Text packets, other styles, playback, menus and STOCK stay stock. */
 other = battery; other.type = 1; unchanged(other);
 other = battery; other.style = 6; unchanged(other);
 mode = FM_CAMERA_STATE_PLAYBACK; unchanged(battery); unchanged(film); mode = FM_CAMERA_STATE_REC;
 menu_active = 1; unchanged(battery); unchanged(focal); menu_active = 0;
 phone = false; unchanged(battery); unchanged(film); unchanged(focal);
 phone = true; moved(battery, 685, 18);
 /* lib/films publishes its icon at (32,7) in the viewfinder's layout too, 640
  * units wide: the LCD's place there is off the screen. */
 display_width = 1024; unchanged(film); unchanged(focal); display_width = 720;
 moved(film, 682, 433);
 /* Targets never overlap each other and stay on the 720x480 display. */
 for (int i = 0; i < CORNER_ITEMS; ++i) {
  int w = i == CORNER_BATTERY ? 30 : 36, h = i == CORNER_BATTERY ? 14 : 36;
  assert(corners[i].x >= 0 && corners[i].x + w <= 720);
  assert(corners[i].y >= 0 && corners[i].y + h <= 480);
 }
 assert(corners[CORNER_FOCAL_LENGTH].y + 36 <= corners[CORNER_FILM].y);
 return 0;
}
'''

X100T = r'''
int main(void) {
 FM_StockDisplay_cornersMove(wanted);
 static const unsigned int batteries[] = {0xff00027f, 0xff000281, 0xff000284, 0xff000287, 0xff000288, 0xff00028a};
 struct packet battery = {.id = 0xff000284, .style = 5, .x = 609, .y = 444, .width = 30, .height = 14, .tail = {7}};
 struct packet film = {.id = 0xff0003e0, .style = 5, .x = 322, .y = 7, .width = 36, .height = 36, .tail = {9}};
 struct packet lens = film; lens.x = 142;
 for (unsigned int i = 0; i < sizeof batteries / sizeof *batteries; ++i) {
  battery.id = batteries[i]; moved(battery, 685, 18);
 }
 moved(film, 682, 433);
 lens.id = 0xff0002e8; moved(lens, 682, 395);
 lens.id = 0xff0002e9; moved(lens, 682, 395);
 assert(FM_StockDisplay_cornerMoves[CORNER_BATTERY] == 6 && FM_StockDisplay_cornerMoves[CORNER_FILM] == 1 &&
        FM_StockDisplay_cornerMoves[CORNER_FOCAL_LENGTH] == 2);
 /* Other sprites, sizes and places, the X70's among them, stay stock. */
 struct packet other = battery; other.id = 0xff00027e; unchanged(other);
 other.id = 0xff00028b; unchanged(other);
 other.id = 0xff000280; other.width = 60; other.height = 48; unchanged(other);
 other = battery; other.x = 640; other.y = 30; unchanged(other);
 other = battery; other.style = 6; unchanged(other);
 other = film; other.x = 32; unchanged(other);
 other = film; other.id = 0; unchanged(other);
 other = lens; other.id = 0xff0002ea; unchanged(other);
 other = lens; other.id = 0xff000022; other.x = 70; unchanged(other);
 mode = FM_CAMERA_STATE_PLAYBACK; unchanged(battery); mode = FM_CAMERA_STATE_REC;
 menu_active = 1; unchanged(film); menu_active = 0;
 /* Its viewfinder is 1024 wide, electronic or optical: every item stays. */
 display_width = 1024; unchanged(battery); unchanged(film); unchanged(lens); display_width = 720;
 moved(battery, 685, 18);
 return 0;
}
'''


class Corners(unittest.TestCase):
    def check(self, name, packet, packet_part, places, tests):
        """Compile the maintained filter against a body's packet layout and places, and run it."""
        source = (SOURCE / 'corners.c').read_text()
        source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
        c = PART / 'out/tests' / f'{name}.c'
        write_if_changed(c, HEADER + packet + HELPERS + source + tests)
        includes = (SOURCE, places / 'include', STOCK_DISPLAY / 'camera' / packet_part / 'include')
        obj = HostObject(c, FLAGS, includes, optional_warnings=False)
        binary = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'stock-display-exr2-{name}', (obj,)))
        subprocess.run([str(binary)], check=True)

    def test_filter_moves_only_the_three_stock_positions(self):
        self.check('corners', TYPED, 'packet-typed', PART, X70)

    def test_x100t_moves_its_lcd_items_and_leaves_its_viewfinder_stock(self):
        self.check('corners-conversion-lens', UNTYPED, 'packet-untyped', PART.parent / 'corners-conversion-lens', X100T)


if __name__ == '__main__':
    unittest.main()
