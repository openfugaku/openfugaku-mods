"""The X-Processor 4 footer hints (../footer_hints.c) on the host: the parts a screen pass draws in
the help bar, in the layout of the frame being painted, and FujiMod's footer side for them.

The part records are the ones the emulated X-T4 2.12 drew: the I.Q.
menu page with BACK EXIT, and the FILM SIMULATION chooser on PROVIA (its film list reaching the help
bar), on ACROS (the SET / SELECT hint bar) and on NOSTALGIC Neg. (nothing there)."""
import ctypes
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

XP4 = Path(__file__).resolve().parents[1]
LIB = XP4.parents[1]
HOST = Path(__file__).resolve().parent / 'host'
FUJIMOD = LIB.parent / 'fujimod'
from decomp.mods.fujimod.footer_layout import LEFT, RIGHT, layout, text_width  # noqa: E402

pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')


def part(x, y, width, height, group=(0, 0)):
    """A UILIB part record: x, y, the group offset and the size at +0x10."""
    return struct.pack('<16xhhhhHH', x, y, group[0], group[1], width, height) + bytes(0x30)


BACKGROUND = part(0, 0, 640, 480)
SIDE_PANEL = part(0, 60, 55, 420)
LAST_ROW = part(120, 404, 330, 32)
BACK_PLATE = part(460, 447, 60, 30)
EXIT_TEXT = part(520, 450, 0, 0)
MENU_PAGE = [BACKGROUND, SIDE_PANEL, LAST_ROW, BACK_PLATE, EXIT_TEXT]

HINT_GROUP = (-92, 88)
CHOOSER = [part(0, 0, 48, 480), part(48, 0, 2, 480), part(460, 0, 10, 480), part(200, 272, 250, 90)]
FILM_LIST_CELLS = [part(10, 0, 50, 50, (460, 415)), part(10, 0, 50, 50, (460, 465)),
                   part(520, 470, 40, 40)]
HINT_BAR = [part(182, 360, 176, 30, HINT_GROUP), part(362, 360, 176, 30, HINT_GROUP),
            part(213, 360, 0, 0, HINT_GROUP), part(392, 360, 0, 0, HINT_GROUP),
            part(182, 360, 30, 30, HINT_GROUP), part(362, 360, 30, 30, HINT_GROUP),
            part(362, 392, 176, 30, HINT_GROUP)]


@pytest.fixture()
def hints(tmp_path):
    target = tmp_path / 'hints.so'
    sources = [XP4 / 'footer_hints.c', HOST / 'stock.c', LIB / 'osd-image/xp4/osd_image.c']
    includes = [HOST, LIB / 'osd-image/xp4/include', LIB.parent / 'include']
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Werror', '-Wno-int-to-pointer-cast',
                    '-Wno-unused-function', *(f'-I{i}' for i in includes), *map(str, sources), '-o', str(target)],
                   check=True)
    lib = ctypes.CDLL(str(target))
    lib.test_queue.argtypes = [ctypes.c_char_p]
    lib.FM_MenuFooter_drawScreen.argtypes = [ctypes.POINTER(ctypes.c_uint)]
    lib.x70_osd_frame_begin.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_frame_layout.argtypes = [ctypes.c_uint, ctypes.c_uint]
    lib.FM_MenuFooter_partDrawn.argtypes = [ctypes.c_char_p]
    lib.keep = []
    return lib


def draw(lib, parts, screen=0x151):
    """One uilib_screen_draw pass that draws `parts`; returns what the stock draw returned."""
    for record in parts:
        buffer = ctypes.create_string_buffer(record, len(record))
        lib.keep.append(buffer)
        lib.test_queue(buffer)
    args = (ctypes.c_uint * 4)(screen, 0x4000, 0, 0)
    assert lib.FM_MenuFooter_drawScreen(args) == 1
    return args[0]


def reported(lib, width=900, height=600, layout_size=None):
    """x70_menu_footer_hints while painting a width x height frame."""
    pixels = (ctypes.c_uint * 4)()
    lib.x70_osd_frame_begin(pixels, width, height, 0)
    if layout_size:
        lib.x70_osd_frame_layout(*layout_size)
    left, right = ctypes.c_int(), ctypes.c_int()
    found = lib.x70_menu_footer_hints(ctypes.byref(left), ctypes.byref(right))
    lib.x70_osd_frame_end()
    return (left.value, right.value) if found else None


def footer_side(hint, firmware):
    """build_overlay.c's footer_side for the X-Processor 4, with the blocks the build places."""
    glyphs = {g['ch'] if isinstance(g['ch'], str) else chr(g['ch']): g
              for g in json.loads((FUJIMOD / 'assets/glyphs.json').read_text())['glyphs']}
    baselines = json.loads((FUJIMOD / 'assets/baselines.json').read_text())
    lines = ['X-T4 0.0.0-0123456 2026-11-11', 'github.com/openfugaku']
    widths = [text_width(line, glyphs) for line in lines]
    blocks = {}
    for side in (RIGHT, LEFT):
        placed = layout(widths, 110, baselines['brand'], baselines['detail'], side, firmware)
        blocks[side] = (placed['brand'][0], max(x + w for (x, _), w in zip(placed['lines'], widths)))
    if hint is None:
        return 'left'
    if hint[1] <= blocks[RIGHT][0]:
        return 'right'
    if hint[0] >= blocks[LEFT][1]:
        return 'left'
    return 'hidden'


def test_the_menu_page_reports_back_exit_and_keeps_the_footer_left(hints):
    assert draw(hints, MENU_PAGE) == 0x151 + 0x4000          # the stock draw's result is returned
    assert reported(hints) == (646, 900)                     # x 460.. in 640 columns, on 900
    assert reported(hints, 720, 480) == (517, 720)           # the X-T3's 720x480 menu
    assert reported(hints, 1280, 960, (900, 600)) == (646, 900)   # the viewfinder, menu layout
    assert footer_side(reported(hints), 'xt4-212') == 'left'
    assert footer_side(reported(hints, 720, 480), 'xt3-511') == 'left'


def test_the_chooser_hint_bar_hides_the_footer_and_its_film_list_keeps_it_left(hints):
    draw(hints, CHOOSER + FILM_LIST_CELLS, 0x150)
    assert reported(hints) == (660, 788)                     # the list cells at x 470..560
    assert footer_side(reported(hints), 'xt4-212') == 'left'
    draw(hints, CHOOSER + FILM_LIST_CELLS + HINT_BAR, 0x150)   # ACROS: SET / SELECT from x 90
    assert reported(hints) == (126, 900)
    assert footer_side(reported(hints), 'xt4-212') == 'hidden'
    draw(hints, CHOOSER, 0x150)                              # NOSTALGIC Neg.: nothing in the help bar
    assert reported(hints) is None
    assert footer_side(reported(hints), 'xt4-212') == 'left'


def test_parts_that_cover_the_help_bar_from_above_or_end_above_it_are_not_hints(hints):
    draw(hints, [BACKGROUND, SIDE_PANEL, LAST_ROW, part(460, 0, 10, 480), part(0, 480, 640, 30),
                 part(5, 449, 30, 0), part(300, 440, 0, 0, (0, 40))])
    assert reported(hints) is None


def test_a_pass_without_parts_keeps_the_last_and_parts_outside_a_pass_do_not_count(hints):
    draw(hints, MENU_PAGE)
    draw(hints, [])
    assert reported(hints) == (646, 900)
    stray = ctypes.create_string_buffer(HINT_BAR[0], len(HINT_BAR[0]))
    hints.FM_MenuFooter_partDrawn(stray)
    assert reported(hints) == (646, 900)


def test_nothing_is_reported_before_a_pass_or_outside_a_frame(hints):
    assert reported(hints) is None
    draw(hints, MENU_PAGE)
    left, right = ctypes.c_int(-1), ctypes.c_int(-1)
    assert hints.x70_menu_footer_hints(ctypes.byref(left), ctypes.byref(right)) == 0
