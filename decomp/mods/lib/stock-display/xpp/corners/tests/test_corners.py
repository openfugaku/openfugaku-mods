"""Execute the X-Processor Pro corner filter with each body's places on the host."""
from pathlib import Path
import re
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[7]

from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

PART = ROOT / 'decomp/mods/lib/stock-display/xpp/corners'
SOURCE = PART / 'arch/arm32'


def places(target):
    """The body's XPP_STOCK_DISPLAY_CORNER* definitions, from its target header."""
    if target == 'xs10-311':
        return ''    # its places are in xp4/corners' header
    header = (ROOT / f'decomp/mods/targets/{target}.h').read_text()
    found = re.findall(r'^#define XPP_STOCK_DISPLAY_CORNER(?:[^\\\n]|\\\n)*', header, re.M)
    assert found, target
    return '\n'.join(found)


def battery_sprite():
    text = (PART.parent / 'battery-sprite/arch/arm32/battery_sprite.c').read_text()
    return '\n'.join(line for line in text.splitlines() if not line.startswith(('#include', 'extern')))


class Corners(unittest.TestCase):
    def test_xpp_target_maps_preserve_packets_and_filter_scope(self):
        source = (SOURCE / 'corners.c').read_text()
        source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
        fixtures = {
            'x100f-212': (0x23, 587, 444, 682, 168, 0xff0000f9, 0xff0002b6),
            'xt20-211': (0x2b, 587, 444, 682, 204, 0xff0000fe, 0xff000236),
            'xs10-311': (0x36, 587, 444, 682, 168, 0xff0000fe, 0xff000236),
        }
        for target, fixture in fixtures.items():
            with self.subTest(target=target):
                screen, bx, by, fx, fy, battery, film = fixture
                header = '''
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
''' + places(target) + '''
#include "corners.h"
typedef bool (*FM_StockDisplayCornersWanted)(void);
int FM_StockDisplayXpp_cornersMoved(void);
static bool phone = true;
static bool wanted(void) { return phone; }
#define X70_SHARED
#define FM_STOCK_DISPLAY_FILTER(order, name)
#define FM_HOOK_ENTRY_ARGS(target, handler)
volatile unsigned char ui_mode = 3, menu_open[1];
volatile unsigned int xp4_menu_drawn_screen;
volatile unsigned short osd_current_screen;
struct FM_StockDisplayChain { int unused; };
static unsigned char sent[OBJECT_BYTES];
static unsigned int sends;
static void FM_StockDisplay_next(void *data, const struct FM_StockDisplayChain *next)
{ (void)next; ++sends; memcpy(sent, data, sizeof sent); }
'''
                target_source = battery_sprite() if target == 'xt20-211' else ''
                tests = '''
static short packet[OBJECT_BYTES / 2] __attribute__((aligned(4)));
static void object(unsigned int resource, int x, int y, int w, int h)
{
 memset(packet, 0xa5, sizeof packet);
 *(unsigned int *)((unsigned char *)packet + OBJECT_RESOURCE) = resource;
 packet[OBJECT_X / 2] = x - 13; packet[OBJECT_Y / 2] = y - 17;
 packet[OBJECT_OFFSET_X / 2] = 13; packet[OBJECT_OFFSET_Y / 2] = 17;
 packet[OBJECT_W / 2] = w; packet[OBJECT_H / 2] = h;
 packet[OBJECT_CLIP_X / 2] = 7; packet[OBJECT_CLIP_Y / 2] = 9;
 packet[OBJECT_CLIP_W / 2] = 3;
}
static void check(int dx, int dy)
{
 short before[OBJECT_BYTES / 2], expected[OBJECT_BYTES / 2];
 memcpy(before, packet, sizeof before); memcpy(expected, packet, sizeof expected);
 expected[OBJECT_X / 2] += dx; expected[OBJECT_Y / 2] += dy;
 expected[OBJECT_CLIP_X / 2] += dx; expected[OBJECT_CLIP_Y / 2] += dy;
 sends = 0; corner_object(packet, 0);
 assert(sends == 1 && !memcmp(before, packet, sizeof before));
 assert(!memcmp(sent, expected, sizeof expected));
}
int main(void) {
 FM_StockDisplay_cornersMove(wanted);
'''
                to = (634, 18) if target == 'xs10-311' else (680, 16)
                tests += f'''
 osd_current_screen = {screen};
 object({battery}u, {bx}, {by}, 30, 14); check({to[0] - bx}, {to[1] - by});
 object({film}u, {fx}, {fy}, 36, 36); check({682 - fx}, {434 - fy});
 assert(FM_StockDisplay_cornerMoves[0] == 1);
 phone = false; check(0, 0);
 phone = true;
 menu_open[0] = 1; check(0, 0); menu_open[0] = 0;
 ui_mode = 5; check(0, 0); ui_mode = 3;
 osd_current_screen = {screen + 1}; check(0, 0); osd_current_screen = {screen};
 object({film}u, {fx + 1}, {fy}, 36, 36); check(0, 0);
 object({film}u, {fx}, {fy}, 35, 36); check(0, 0);
'''
                if target == 'xt20-211':
                    tests += '''
 object(0xff00008au, 587, 444, 30, 14); check(93, -428);
 object(0xff0000fdu, 587, 444, 30, 14); check(0, 0);
 object(0xff000244u, 682, 204, 36, 36); check(0, 0);
 unsigned int direct[] = {579, 444, 30, 14, 0xff0000ffu};
 assert(!FM_StockDisplay_cornerBatterySprite(direct));
 assert(direct[0] == 680 && direct[1] == 16 && direct[4] == 0xff0000ffu);
 assert(FM_StockDisplay_cornerSpriteMoves == 1);
 direct[0] = 579; direct[1] = 444; phone = false;
 assert(!FM_StockDisplay_cornerBatterySprite(direct) && direct[0] == 579 && direct[1] == 444);
 phone = true; menu_open[0] = 1;
 assert(!FM_StockDisplay_cornerBatterySprite(direct) && direct[0] == 579);
 menu_open[0] = 0; osd_current_screen = 0x2c;
 assert(!FM_StockDisplay_cornerBatterySprite(direct) && direct[0] == 579);

'''
                tests += ' return 0;\n}\n'
                out = PART / 'out/tests' / target
                c = out / 'corners_host.c'
                if target == 'xs10-311':
                    tests = tests.replace('osd_current_screen', 'xp4_menu_drawn_screen')
                write_if_changed(c, header + source + target_source + tests)
                obj = HostObject(c, ('-std=c11', '-Wall', '-Wextra', '-Werror'),
                                 (SOURCE, (PART.parents[1] / 'xp4/corners' if target == 'xs10-311' else PART) / 'include'),
                                 optional_warnings=False)
                binary = HostBuilder(ROOT, cc='cc').build_check(
                    HostLink(f'stock-display-xpp-corners-{target}', (obj,)))
                subprocess.run([str(binary)], check=True)



if __name__ == '__main__':
    unittest.main()
