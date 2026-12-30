"""The photo's film from its MakerNote code to its playback sprite, in the maintained C."""
from pathlib import Path
import subprocess

import pytest

from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[4]
SOURCE = ROOT / 'decomp/mods/lib/films/picker/playback_icon.c'
PACKETS = ROOT / 'decomp/mods/lib/stock-display/camera'

# Stock's side: the decoder's film codes (metadata_classification.h) and a
# playback screen, which asks film by film and draws the first match at once.
STOCK = '''
#include <assert.h>
#include <string.h>
#define FILM_FIRST 14
#define FILM_COUNT 10
#define FILM_USER_FIRST 200
#define FILM_USER_LAST 215
#define FM_HOOK_ENTRY(function, handler)
#define FM_STOCK(function) stock_##function
#define FM_STOCK_DISPLAY_FILTER(order, name)
union PlaybackExifMetadata { struct { unsigned char unknown[0x4fe]; unsigned short value_4fe; } tags; };
union PlaybackDecodedMetadata { struct { unsigned char unknown[0xd0]; int value_d0; } record; };
struct FM_StockDisplayChain { int unused; };
static int photo, blocked;
static unsigned int drawn[4][FM_STOCK_DISPLAY_PACKET_BYTES / 4], count;
static void stock_playback_decode_exif_metadata(void *destination, void *source)
{
    static const unsigned short codes[] = {0, 0x100, 0x110, 0x120, 0x130, 0x200, 0x500, 0x501, 0x600};
    int film = -1, i;
    for (i = 0; i < 9; ++i) if (codes[i] == ((union PlaybackExifMetadata *)source)->tags.value_4fe) film = i;
    ((union PlaybackDecodedMetadata *)destination)->record.value_d0 = film;
}
static int stock_overlay_menu_option170_matches_when_not_mode4(int film) { return !blocked && film == photo; }
static unsigned int film_identity_icon(int id) { return id == 20 ? 0x1234 : id == 200 ? 0x5678 : 0; }
static void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{ (void)next; assert(count < 4); memcpy(drawn[count++], packet, sizeof drawn[0]); }
'''
TESTS = '''
static unsigned int packet_of(unsigned int *packet, unsigned int id, unsigned int width, unsigned int height)
{
    memset(packet, 0x5a, FM_STOCK_DISPLAY_PACKET_BYTES);
    packet[FM_STOCK_DISPLAY_PACKET_ID / 4] = id;
    packet[FM_STOCK_DISPLAY_PACKET_POSITION / 4] = 0x143u << 16 | 0x25e;
    packet[FM_STOCK_DISPLAY_PACKET_SIZE / 4] = height << 16 | width;
    return id;
}
/* One screen: stock's film sprite, if any, then the next item. */
static unsigned int screen(unsigned int width, unsigned int height)
{
    static const int order[] = {0, 5, 3, 7, 6, -1, 8};
    unsigned int packet[FM_STOCK_DISPLAY_PACKET_BYTES / 4], i;
    count = 0;
    for (i = 0; i < 7; ++i)
        if (photo_film_matches(order[i]) == 1) {
            packet_of(packet, 0xff0001dc + i, width, height);
            photo_film_sprite(packet, 0);
            break;
        }
    packet_of(packet, 0xff000099, 40, 20);
    photo_film_sprite(packet, 0);
    assert(drawn[count - 1][FM_STOCK_DISPLAY_PACKET_ID / 4] == 0xff000099);
    assert(!memcmp(drawn[count - 1], packet, sizeof packet));       /* never the next item's artwork */
    return count == 2 ? drawn[0][FM_STOCK_DISPLAY_PACKET_ID / 4] : 0;
}
static int decode(unsigned int mode)
{
    static union PlaybackExifMetadata source;
    static union PlaybackDecodedMetadata destination;
    source.tags.value_4fe = (unsigned short)mode;
    photo_film_decode(&destination, &source);
    return destination.record.value_d0;
}
int main(void)
{
    /* Stock films, unknown films and codes past the last film keep stock's answer. */
    assert(decode(0) == 0 && decode(0x200) == 5 && decode(0x600) == 8);
    assert(decode(0x700) == -1 && decode(0xf000) == -1 && decode(0xf300) == -1 && decode(0xffff) == -1);
    assert(decode(0xf10a) == -1 && decode(0xf1ff) == -1 && decode(0xf210) == -1);
    assert(decode(0xf100) == 14 && decode(0xf106) == 20 && decode(0xf109) == 23);
    assert(decode(0xf200) == 200 && decode(0xf20f) == 215);

    photo = decode(0x200); assert(screen(60, 30) == 0xff0001dd);        /* VELVIA: stock's own sprite */
    assert(drawn[0][FM_STOCK_DISPLAY_PACKET_SIZE / 4] == (30u << 16 | 60));
    photo = decode(0); assert(screen(60, 30) == 0xff0001dc);
    photo = decode(0x700); assert(screen(60, 30) == 0xff0001e1);        /* stock's -1 branch, which tests saturation */

    photo = decode(0xf106); assert(screen(60, 30) == 0x1234);           /* ACROS on the information screen */
    assert(drawn[0][FM_STOCK_DISPLAY_PACKET_POSITION / 4] == (0x143u << 16 | (0x25e + 15)));
    assert(drawn[0][FM_STOCK_DISPLAY_PACKET_SIZE / 4] == (30u << 16 | 30));
    assert(screen(36, 36) == 0x1234);                                   /* and on the playback screen */
    assert(drawn[0][FM_STOCK_DISPLAY_PACKET_POSITION / 4] == (0x143u << 16 | 0x25e));
    photo = decode(0xf200); assert(screen(36, 36) == 0x5678);           /* a card film */
    photo = decode(0xf203); assert(screen(36, 36) == 0);                /* a card film this SD card lacks */
    blocked = 1; photo = decode(0xf106); assert(screen(36, 36) == 0);   /* stock shows no photo details */
    return 0;
}
'''


@pytest.mark.parametrize('layout', ['typed', 'untyped'])
def test_photo_film_icon(layout):
    body = '\n'.join(line for line in SOURCE.read_text().splitlines() if not line.startswith('#include'))
    packet = (PACKETS / f'packet-{layout}/include/fm_stock_display_packet_{layout}.h').read_text()
    c = ROOT / f'decomp/mods/film-sims/out/tests/playback_icon/{layout}.c'
    write_if_changed(c, packet + STOCK + body + TESTS)
    obj = HostObject(c, ('-std=c11', '-Wall', '-Wextra', '-Werror'), optional_warnings=False)
    binary = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'film-playback-icon-{layout}', (obj,)))
    subprocess.run([str(binary)], check=True, capture_output=True)
